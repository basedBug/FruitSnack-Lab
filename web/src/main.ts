import '@picocss/pico/css/pico.min.css';
import 'uplot/dist/uPlot.min.css';
import './styles/app.css';

import { api } from './api';
import { AdvancedView } from './components/advanced';
import { toast } from './components/toast';
import { ConsoleView } from './views/console';
import { DashboardView } from './views/dashboard';
import { connectEvents } from './sse';
import { store } from './store';
import type { Connection } from './types';

const routes = ['dashboard', 'console'] as const;
let dashboard: DashboardView | null = null;
let events: EventSource | null = null;

function routeName(): (typeof routes)[number] {
  const raw = window.location.hash.replace(/^#/, '');
  if (raw === 'temperature') return 'dashboard';
  return (routes as readonly string[]).includes(raw) ? (raw as (typeof routes)[number]) : 'dashboard';
}

function showRoute(): void {
  const route = routeName();
  document.querySelectorAll<HTMLElement>('.page').forEach((page) => {
    page.classList.toggle('active', page.id === route);
  });
  document.querySelectorAll<HTMLAnchorElement>('[data-route]').forEach((link) => {
    const active = link.dataset.route === route;
    link.classList.toggle('active', active);
    link.setAttribute('aria-selected', active ? 'true' : 'false');
  });
  if (window.location.hash !== `#${route}`) {
    history.replaceState(null, '', `#${route}`);
  }
  const resetScroll = () => window.scrollTo({ top: 0, left: 0, behavior: 'auto' });
  resetScroll();
  // The browser applies the initial fragment scroll after the first paint;
  // reset once more so a direct #dashboard load does not hide the page head.
  requestAnimationFrame(resetScroll);
  window.setTimeout(resetScroll, 50);
  if (route === 'dashboard') dashboard?.resize();
}

function trackConnection(connection: Connection): void {
  document.body.dataset.conn = connection;
  if (connection === 'offline') {
    // Keep the last values visible but make it obvious they are stale.
    document.body.classList.add('offline');
  } else {
    document.body.classList.remove('offline');
  }
}

async function loadInitial(): Promise<void> {
  const state = await api.getState();
  store.setState(state);
  store.setConnection('online');

  const [config, info, telemetry, logs] = await Promise.allSettled([
    api.getConfig(),
    api.getInfo(),
    api.getTelemetry(0, 400),
    api.getLogs(0),
  ]);
  if (config.status === 'fulfilled') store.setConfig(config.value);
  if (info.status === 'fulfilled') store.setInfo(info.value);
  if (telemetry.status === 'fulfilled') store.replaceSamples(telemetry.value.samples ?? []);
  if (logs.status === 'fulfilled') store.setLogs(logs.value.lines ?? []);
}

async function resync(): Promise<void> {
  try {
    const state = await api.getState();
    store.setState(state);

    const lastSample = store.samples.length > 0 ? store.samples[store.samples.length - 1].t : 0;
    const telemetry = await api.getTelemetry(lastSample, 400);
    if (telemetry.samples?.length) store.appendSamples(telemetry.samples);

    const lastLog = store.logs.length > 0 ? store.logs[store.logs.length - 1].seq : 0;
    const logs = await api.getLogs(lastLog);
    for (const line of logs.lines ?? []) store.addLog(line);

    const config = await api.getConfig();
    store.setConfig(config);
    store.setConnection('online');
  } catch {
    store.setConnection(store.state ? 'reconnecting' : 'offline');
  }
}

function connect(): void {
  events = connectEvents({
    onOpen: () => {
      store.setConnection('online');
      void resync();
    },
    onError: () => {
      store.setConnection(store.state ? 'reconnecting' : 'offline');
    },
    onState: (state) => store.setState(state),
    onSamples: (samples) => store.appendSamples(samples),
    onLog: (entry) => store.addLog(entry),
  });
}

function startPolling(): void {
  window.setInterval(() => {
    const stale = store.connection === 'online' && Date.now() - store.lastStateAt > 5000;
    if (store.connection === 'online' && !stale) return;
    if (stale) store.setConnection('reconnecting');

    api
      .getState()
      .then((state) => {
        store.setState(state);
        store.setConnection('online');
      })
      .catch(() => {
        store.setConnection('offline');
      });
  }, 2000);
}

async function init(): Promise<void> {
  const dashboardView = new DashboardView();
  const consoleView = new ConsoleView();
  const advanced = new AdvancedView();
  dashboard = dashboardView;

  dashboardView.init();
  consoleView.init();
  advanced.init();

  store.subscribe<Connection>('connection', (connection) => trackConnection(connection));
  trackConnection(store.connection);

  window.addEventListener('hashchange', showRoute);
  window.addEventListener('resize', () => dashboardView.resize());
  showRoute();

  try {
    await loadInitial();
  } catch (error) {
    store.setConnection('offline');
    toast('Cannot reach device. Retrying…', 'error');
    console.error(error);
  }

  connect();
  startPolling();
}

void init();

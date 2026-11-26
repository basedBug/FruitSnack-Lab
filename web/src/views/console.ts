import { api, ApiError } from '../api';
import { toast } from '../components/toast';
import { clock, need } from '../dom';
import { store } from '../store';
import type { Connection, LogEntry } from '../types';

function errorText(error: unknown): string {
  if (error instanceof ApiError) return error.serverError ?? error.message;
  if (error instanceof Error) return error.message;
  return String(error);
}

function setStatus(element: HTMLElement, state: Connection): void {
  element.dataset.state = state;
  element.title = state;
  const label = element.querySelector('.status-text');
  if (label) label.textContent = state;
  else element.textContent = state;
}

export class ConsoleView {
  private readonly terminal = need<HTMLElement>('terminal');
  private readonly lines = need<HTMLElement>('terminal-lines');
  private readonly form = need<HTMLFormElement>('console-form');
  private readonly input = need<HTMLInputElement>('console-input');
  private readonly autoscroll = need<HTMLInputElement>('autoscroll');
  private readonly history: string[] = [];
  private historyIndex = -1;
  private renderedSeq = 0;

  init(): void {
    this.form.addEventListener('submit', (event) => {
      event.preventDefault();
      void this.submit(this.input.value);
    });

    this.input.addEventListener('keydown', (event) => {
      if (event.key === 'ArrowUp') {
        event.preventDefault();
        this.navigateHistory(-1);
      } else if (event.key === 'ArrowDown') {
        event.preventDefault();
        this.navigateHistory(1);
      }
    });

    need<HTMLButtonElement>('console-clear').addEventListener('click', () => {
      store.clearLogs();
      this.lines.replaceChildren();
      this.renderedSeq = 0;
    });

    document.querySelectorAll<HTMLButtonElement>('.quick[data-command]').forEach((button) => {
      button.addEventListener('click', () => {
        const command = button.dataset.command ?? '';
        this.input.value = command;
        this.input.focus();
        void this.submit(command);
      });
    });

    store.subscribe<LogEntry>('log', (entry) => this.append(entry));
    store.subscribe<LogEntry[]>('logs', () => this.renderAll());
    store.subscribe<Connection>('connection', (connection) => setStatus(need('console-conn'), connection));

    setStatus(need('console-conn'), store.connection);
    this.renderAll();
  }

  private renderAll(): void {
    this.lines.replaceChildren();
    this.renderedSeq = 0;
    for (const entry of store.logs) this.append(entry);
  }

  private append(entry: LogEntry): void {
    if (entry.seq <= this.renderedSeq) return;
    this.renderedSeq = entry.seq;
    this.addLine(entry.level, entry.text, entry.ts);
  }

  private addLine(level: string, text: string, ts?: number): void {
    const line = document.createElement('div');
    line.className = 'log-line';

    const time = document.createElement('span');
    time.className = 'log-time';
    time.textContent = clock(ts ?? store.state?.uptime ?? 0);

    const levelElement = document.createElement('span');
    levelElement.className = `log-level level-${level}`;
    levelElement.textContent = level.toUpperCase();

    const message = document.createElement('span');
    message.className = 'log-text';
    message.textContent = text;

    line.append(time, levelElement, message);
    this.lines.appendChild(line);

    while (this.lines.childElementCount > 500) {
      this.lines.firstElementChild?.remove();
    }
    if (this.autoscroll.checked) {
      this.terminal.scrollTop = this.terminal.scrollHeight;
    }
  }

  private async submit(raw: string): Promise<void> {
    const command = raw.trim();
    if (command.length === 0) return;

    this.input.value = '';
    this.history.push(command);
    if (this.history.length > 50) this.history.shift();
    this.historyIndex = -1;
    this.addLine('cmd', command);

    try {
      const reply = await api.postConsole(command);
      this.addLine(reply.ok ? 'ok' : 'error', reply.text || (reply.ok ? 'ok' : 'command failed'));
    } catch (error) {
      const message = errorText(error);
      this.addLine('error', message);
      toast(message, 'error');
    }
  }

  private navigateHistory(direction: number): void {
    if (this.history.length === 0) return;
    if (this.historyIndex === -1) {
      this.historyIndex = this.history.length - 1;
    } else {
      this.historyIndex += direction;
    }
    if (this.historyIndex < 0) this.historyIndex = 0;
    if (this.historyIndex >= this.history.length) {
      this.historyIndex = -1;
      this.input.value = '';
      return;
    }
    this.input.value = this.history[this.historyIndex];
    this.input.setSelectionRange(this.input.value.length, this.input.value.length);
  }
}

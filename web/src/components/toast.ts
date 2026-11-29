let stack: HTMLElement | null = null;

export function toast(message: string, tone: 'info' | 'success' | 'warn' | 'error' = 'info'): void {
  if (!stack) stack = document.getElementById('toast-stack');
  if (!stack) return;

  const item = document.createElement('div');
  item.className = `toast toast-${tone}`;
  item.textContent = message;
  stack.appendChild(item);

  window.setTimeout(() => {
    item.classList.add('leaving');
    window.setTimeout(() => item.remove(), 220);
  }, 4200);
}

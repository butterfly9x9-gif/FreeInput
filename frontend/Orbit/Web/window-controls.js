/* Only the isolated desktop preview opts into this window-only protocol. */
(() => {
  if (!window.__freeInputDesktopPreview || !window.chrome?.webview) return;
  function mount() {
    const top = document.querySelector('header.top');
    if (!top || document.getElementById('fi-window-controls')) return;
    document.documentElement.classList.add('fi-preview-native');
    const controls = document.createElement('div');
    controls.id = 'fi-window-controls';
    controls.setAttribute('role', 'group');
    controls.setAttribute('aria-label', '窗口控制');
    const send = action => chrome.webview.postMessage({type:'freeinput-preview-window', action});
    const icons = {
      close:'<path d="m4 4 8 8M12 4l-8 8"/>',
      minimize:'<path d="M3 11h10"/>',
      maximize:'<rect x="3.5" y="3.5" width="9" height="9"/>',
      restore:'<path d="M6 3h7v7M3 6h7v7H3z"/>'
    };
    const buttons = {};
    for (const [action,label] of [['minimize','最小化窗口'],['maximize','最大化窗口'],['close','关闭窗口']]) {
      const button = document.createElement('button');
      button.type = 'button';
      button.dataset.windowAction = action;
      button.setAttribute('aria-label', label);
      button.title = label;
      button.innerHTML = `<svg viewBox="0 0 16 16" aria-hidden="true">${icons[action]}</svg>`;
      button.addEventListener('click', () => send(action === 'maximize' ? 'toggle-maximize' : action));
      controls.append(button);
      buttons[action] = button;
    }
    top.append(controls);
    chrome.webview.addEventListener('message', event => {
      const state = event.data;
      if (state?.type !== 'freeinput-preview-window-state') return;
      const label = state.maximized ? '还原窗口' : '最大化窗口';
      buttons.maximize.setAttribute('aria-label', label);
      buttons.maximize.title = label;
      buttons.maximize.querySelector('svg').innerHTML = icons[state.maximized ? 'restore' : 'maximize'];
      document.documentElement.dataset.windowState = state.maximized ? 'maximized' : 'normal';
    });
    send('get-state');
    // The native resize strips use the same fixed paper colors as the app.
    const syncPaper = () => chrome.webview.postMessage({
      type:'freeinput-preview-window', action:'set-palette', palette:document.body.dataset.palette
    });
    new MutationObserver(syncPaper).observe(document.body, {attributes:true, attributeFilter:['data-palette']});
    syncPaper();
  }
  if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', mount, {once:true});
  else mount();
})();

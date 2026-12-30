// Bind in the renderer owning a Material, Vue font or icon caption.
export function bindCaptionActivation(doc = document) {
  const view = doc.defaultView;
  const style = doc.documentElement.style;
  const previous = style.getPropertyValue('--wc-inactive');
  const priority = style.getPropertyPriority('--wc-inactive');
  const reset = () => style.setProperty('--wc-inactive', previous, priority);
  const update = () => doc.hasFocus() ? reset() : style.setProperty('--wc-inactive', '#b5b5b5');
  view.addEventListener('focus', update);
  view.addEventListener('blur', update);
  update();
  return () => {
    view.removeEventListener('focus', update);
    view.removeEventListener('blur', update);
    reset();
  };
}

// Offline build helper for editable local renderer documents only. Leave
// restricted documents untouched; their host can call bindCaptionActivation.
export function withCaptionActivation(html) {
  if (!/<\/head\s*>/i.test(html) ||
      /<base\b|content-security-policy|\bintegrity\s*=|data-wc-activation/i.test(html)) return html;
  const script = `<script data-wc-activation>(${bindCaptionActivation.toString()})();</script>`;
  return html.replace(/<\/head\s*>/i, tag => script + tag);
}

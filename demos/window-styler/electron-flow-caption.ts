import { createRenderEffect, onCleanup, type Accessor } from "solid-js"

type Command = (action: "close" | "minimize" | "zoom") => Promise<boolean>

// Mount only in an existing top title slot. A loading page owns its full viewport.
export function flowCaption(command: Command, zoom: Accessor<number>) {
  const sheet = new CSSStyleSheet()
  sheet.replaceSync(`
    [data-wc-title] { min-width:0; direction:ltr }
    [data-wc-title] > :not([data-wc-lights]) { min-width:0 }
  `)
  document.adoptedStyleSheets = [...document.adoptedStyleSheets, sheet]
  const style = new CSSStyleSheet()
  style.replaceSync(`
    :host { display:flex; flex:none; align-items:center; align-self:center; direction:ltr;
            -webkit-app-region:no-drag }
    button { appearance:none; display:grid; place-items:center; padding:0; border:0; margin:0;
             flex:none; width:20px; height:20px; background:transparent; -webkit-app-region:no-drag }
    button::before { content:""; display:block; width:12px; height:12px; border-radius:50%;
                     background:var(--color); pointer-events:none }
    button:disabled::before { background:#969696 }
    :host([data-inactive]) button:enabled::before { background-color:#b5b5b5 }
    button:enabled:is(:hover,:active)::before { background-image:linear-gradient(#4c3f31,#4c3f31),linear-gradient(#4c3f31,#4c3f31);
      background-position:center; background-size:7px 1.4px,var(--wc-cross,1.4px 7px); background-repeat:no-repeat; }
    button[data-role="0"]::before { transform:rotate(45deg) }
    button[data-role="1"] { --wc-cross:0 0 }
    button:active:enabled { filter:brightness(.8) }
    button:focus-visible::before { outline:2px solid Highlight; outline-offset:2px }
  `)
  function lights() {
    const host = document.createElement("div")
    host.dataset.wcLights = ""
    host.style.paddingInlineStart = "8px"
    const root = host.attachShadow({mode:"open"})
    root.adoptedStyleSheets = [style]
    for (const [action, color, en, zh] of [
      ["close", "#ff5f57", "Close", "关闭"],
      ["minimize", "#ffbd2e", "Minimize", "最小化"],
      ["zoom", "#28c840", "Maximize / Restore", "最大化 / 还原"],
    ] as const) {
      const button = document.createElement("button")
      button.type = "button"
      button.dataset.role = String(root.childElementCount)
      button.title = navigator.language.startsWith("zh") ? zh : en
      button.setAttribute("aria-label", button.title)
      button.style.setProperty("--color", color)
      button.onmousedown = button.ondblclick = e => e.stopPropagation()
      button.onclick = e => {
        e.stopPropagation()
        void command(action)
      }
      root.append(button)
    }
    return host
  }
  return () => {
    const host = lights()
    const activation = () => { host.toggleAttribute("data-inactive", !document.hasFocus()) }
    activation()
    window.addEventListener("focus", activation)
    window.addEventListener("blur", activation)
    onCleanup(() => {
      window.removeEventListener("focus", activation)
      window.removeEventListener("blur", activation)
    })
    createRenderEffect(() => { host.style.zoom = String(1 / zoom()) })
    return host
  }
}

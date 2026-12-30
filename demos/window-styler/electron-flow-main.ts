import type { BrowserWindow, IpcMainInvokeEvent } from "electron"

// Opt in only for packaged local renderers with an existing title slot.
export function flowCaptionEnabled() {
  return process.platform === "win32" && !process.env.ELECTRON_RENDERER_URL
}

export function flowCaptionCommand(
  event: IpcMainInvokeEvent,
  win: BrowserWindow | null,
  entry: string,
  action: unknown,
) {
  if (!flowCaptionEnabled() || !win || win.isDestroyed() || win.webContents !== event.sender) return false
  const frame = event.senderFrame
  if (!frame || frame !== event.sender.mainFrame || frame.url !== entry || event.sender.getURL() !== entry) return false
  if (action === "close" && win.isClosable()) win.close()
  else if (action === "minimize" && win.isMinimizable()) win.minimize()
  else if (action === "zoom" && win.isMaximizable()) {
    if (win.isMaximized()) win.unmaximize()
    else win.maximize()
  } else return false
  return true
}

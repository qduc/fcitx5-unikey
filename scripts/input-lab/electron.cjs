const {app, BrowserWindow, ipcMain} = require("electron");
const path = require("node:path");
let window;
app.whenReady().then(() => {
  window = new BrowserWindow({
    webPreferences: {sandbox: true, preload: path.join(__dirname, "preload.cjs")}
  });
  ipcMain.on("lab-click", ({sender}) => {
    if (sender !== window.webContents || !window.isFocused()) return;
    for (const type of ["mouseDown", "mouseUp"]) {
      sender.sendInputEvent({type, x: 9, y: 16, button: "left", clickCount: 1});
    }
  });
  window.loadURL(process.argv.at(-1));
});

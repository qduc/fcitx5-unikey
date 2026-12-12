// The disposable page may request only a fixed click inside its own window.
const {ipcRenderer} = require("electron");
window.addEventListener("lab-click", () => ipcRenderer.send("lab-click"));

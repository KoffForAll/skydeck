import QtQuick
import Quickshell.Io

// The preference is bounded and read asynchronously; the widget never reads
// arbitrary data or lets a stalled file block the shell.
Item {
  id: root
  required property string path
  property string value: "auto"
  property bool again: false
  function read() {
    if (reader.running) { again = true; return }
    reader.running = true
  }
  Component.onCompleted: read()
  FileView {
    path: root.path
    preload: false
    watchChanges: true
    printErrors: false
    onFileChanged: root.read()
  }
  Process {
    id: reader
    command: ["timeout", "2", "head", "-c", "65", "--", root.path]
    stdout: StdioCollector {
      id: output
      waitForEnd: true
    }
    onExited: function(code, status) {
      const result = String(output.text || "").trim()
      root.value = code === 0 && ["auto","en","fi","de"].includes(result) ? result : "auto"
      if (root.again) { root.again = false; Qt.callLater(root.read) }
    }
  }
}

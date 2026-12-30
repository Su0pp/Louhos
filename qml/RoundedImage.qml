import QtQuick
import QtQuick.Window

// A local picture with round corners.
Image {
    property string path
    property int roundness: 24 // per cent
    source: path ? "image://rounded/" + roundness + "/" + encodeURIComponent(path) : ""
    sourceSize: Qt.size(Math.round(width * Screen.devicePixelRatio), Math.round(height * Screen.devicePixelRatio))
    asynchronous: true
    visible: status === Image.Ready
}

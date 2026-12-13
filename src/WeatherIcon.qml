// A monochrome weather symbol drawn with Canvas, so the phone build never
// depends on the Nerd Font glyphs the topbar uses — those fonts are not on
// Android, and the emoji font would paint a coloured icon into a black and
// white screen. Every shape is stroked or filled in `color`.

import QtQuick

Item {
    id: icon

    // World Meteorological Organization code, the same numbers the backend
    // stores in the forecast JSON.
    property int code: 0
    property bool night: false
    property color color: "#ffffff"

    readonly property real weight: Math.max(1.4, width / 20)
    implicitWidth: 32
    implicitHeight: 32

    onCodeChanged: canvas.requestPaint()
    onNightChanged: canvas.requestPaint()
    onColorChanged: canvas.requestPaint()
    onWidthChanged: canvas.requestPaint()
    onHeightChanged: canvas.requestPaint()

    function isRain(c) { return (c >= 51 && c <= 67) || (c >= 80 && c <= 82) }
    function isSnow(c) { return (c >= 71 && c <= 77) || c === 85 || c === 86 }
    function isFog(c) { return c === 45 || c === 48 }
    function isStorm(c) { return c >= 95 }
    function isCloud(c) { return c === 2 || c === 3 || isRain(c) || isSnow(c) || isStorm(c) }
    function isClear(c) { return c <= 1 }

    Canvas {
        id: canvas
        anchors.fill: parent

        onPaint: {
            var ctx = getContext("2d")
            var w = width
            var h = height
            ctx.clearRect(0, 0, w, h)
            ctx.strokeStyle = icon.color
            ctx.fillStyle = icon.color
            ctx.lineWidth = icon.weight
            ctx.lineCap = "round"
            ctx.lineJoin = "round"

            var c = icon.code
            var cx = w / 2
            var cy = h / 2

            function sun(x, y, r, rays) {
                ctx.beginPath()
                ctx.arc(x, y, r, 0, Math.PI * 2)
                ctx.stroke()
                if (!rays)
                    return
                for (var i = 0; i < 8; i++) {
                    var a = i * Math.PI / 4
                    ctx.beginPath()
                    ctx.moveTo(x + Math.cos(a) * r * 1.45, y + Math.sin(a) * r * 1.45)
                    ctx.lineTo(x + Math.cos(a) * r * 2.0, y + Math.sin(a) * r * 2.0)
                    ctx.stroke()
                }
            }

            function moon(x, y, r) {
                ctx.beginPath()
                ctx.arc(x, y, r, -Math.PI / 2, Math.PI / 2, false)
                ctx.arc(x - r * 0.7, y, r * 0.95, Math.PI / 2, -Math.PI / 2, true)
                ctx.closePath()
                ctx.fill()
            }

            // Three overlapping circles and a bar: the overlaps vanish because
            // everything is the same colour.
            function cloud(x, y, s) {
                ctx.beginPath()
                ctx.arc(x - s * 0.16, y - s * 0.20, s * 0.24, 0, Math.PI * 2)
                ctx.fill()
                ctx.beginPath()
                ctx.arc(x - s * 0.42, y + s * 0.06, s * 0.17, 0, Math.PI * 2)
                ctx.fill()
                ctx.beginPath()
                ctx.arc(x + s * 0.26, y + s * 0.04, s * 0.20, 0, Math.PI * 2)
                ctx.fill()
                ctx.beginPath()
                ctx.moveTo(x - s * 0.42, y + s * 0.22)
                ctx.lineTo(x + s * 0.40, y + s * 0.22)
                ctx.stroke()
            }

            if (isClear(c)) {
                if (icon.night)
                    moon(cx, cy, w * 0.21)
                else
                    sun(cx, cy, w * 0.20, true)
                return
            }

            var cloudY = cy - (isRain(c) || isSnow(c) || isStorm(c) ? h * 0.13 : h * 0.05)
            var scale = Math.min(w, h) * 0.9

            if (c === 2) {
                if (icon.night)
                    moon(cx - w * 0.20, cy - h * 0.20, w * 0.13)
                else
                    sun(cx - w * 0.18, cy - h * 0.18, w * 0.12, true)
                cloud(cx + w * 0.08, cloudY, scale * 0.82)
            } else if (isFog(c)) {
                cloud(cx, cloudY - h * 0.06, scale * 0.85)
                for (var f = 0; f < 3; f++) {
                    var fy = cy + h * 0.16 + f * h * 0.11
                    ctx.beginPath()
                    ctx.moveTo(cx - w * (f === 1 ? 0.30 : 0.24), fy)
                    ctx.lineTo(cx + w * (f === 1 ? 0.30 : 0.24), fy)
                    ctx.stroke()
                }
            } else {
                cloud(cx, cloudY, scale * 0.9)
                if (isRain(c)) {
                    for (var r = 0; r < 3; r++) {
                        var rx = cx + (r - 1) * w * 0.22
                        ctx.beginPath()
                        ctx.moveTo(rx + w * 0.03, cy + h * 0.14)
                        ctx.lineTo(rx - w * 0.03, cy + h * 0.30)
                        ctx.stroke()
                    }
                } else if (isSnow(c)) {
                    for (var s = 0; s < 3; s++) {
                        var sx = cx + (s - 1) * w * 0.22
                        var sy = cy + h * 0.22
                        ctx.beginPath()
                        ctx.moveTo(sx - w * 0.05, sy)
                        ctx.lineTo(sx + w * 0.05, sy)
                        ctx.moveTo(sx, sy - h * 0.06)
                        ctx.lineTo(sx, sy + h * 0.06)
                        ctx.moveTo(sx - w * 0.035, sy - h * 0.045)
                        ctx.lineTo(sx + w * 0.035, sy + h * 0.045)
                        ctx.moveTo(sx - w * 0.035, sy + h * 0.045)
                        ctx.lineTo(sx + w * 0.035, sy - h * 0.045)
                        ctx.stroke()
                    }
                } else if (isStorm(c)) {
                    ctx.beginPath()
                    ctx.moveTo(cx + w * 0.06, cy + h * 0.10)
                    ctx.lineTo(cx - w * 0.09, cy + h * 0.24)
                    ctx.lineTo(cx + w * 0.02, cy + h * 0.24)
                    ctx.lineTo(cx - w * 0.06, cy + h * 0.40)
                    ctx.lineTo(cx + w * 0.14, cy + h * 0.20)
                    ctx.lineTo(cx + w * 0.03, cy + h * 0.20)
                    ctx.closePath()
                    ctx.fill()
                }
            }
        }
    }
}

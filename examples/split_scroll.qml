pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Fusion
import QtQuick.Window
import KineticQt 1.0

Window {
    id: window
    width: 1000
    height: 700
    visible: true
    title: "Kinetic Qt Scroll"
    color: "#efefef"

    Row {
        anchors.fill: parent
        spacing: 0

        Repeater {
            model: 2

            Item {
                width: window.width / 2
                height: window.height

                Flickable {
                    id: area
                    anchors.fill: parent
                    anchors.margins: 1
                    clip: true
                    contentWidth: width
                    contentHeight: content.height + 16
                    property int blockCount: 40
                    property real nextLoadAt: originY + Math.max(0, contentHeight - height) * 0.75

                    Column {
                        id: content
                        x: 8
                        y: 8
                        width: area.width - 16 - 14
                        spacing: 8

                        Repeater {
                            model: area.blockCount

                            Rectangle {
                                width: content.width
                                height: 120
                                color: Qt.rgba(Math.random(), Math.random(), Math.random(), 1)
                                border.width: 1
                                border.color: "#ababab"
                            }
                        }
                    }

                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AlwaysOn }

                    Kinetic.enabled: true

                    onContentYChanged: {
                        if (contentY >= nextLoadAt) {
                            blockCount += 10
                            Qt.callLater(function() {
                                nextLoadAt = originY + Math.max(0, contentHeight - height) * 0.75
                            })
                        }
                    }
                }

                Rectangle {
                    anchors.fill: parent
                    color: "transparent"
                    border.width: 1
                    border.color: "#ababab"
                }
            }
        }
    }
}

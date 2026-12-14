import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Page {
    id: root

    signal navigateRequested(string targetScreen)

    background: Rectangle {
        color: "#ffffff"
    }

    function openCalibrationPage(url) {
        if (!deviceNumber.acceptableInput ||
                deviceNumber.text.trim().length === 0) {
            validationMessage.text = "Enter a numeric device number first.";
            return;
        }

        if (!appContext.beginCalibrationSession(deviceNumber.text.trim())) {
            validationMessage.text = appContext.calibrationSessionStatus;
            return;
        }

        validationMessage.text = appContext.calibrationSessionStatus;
        nav.push(url);
    }

    function startNewSession() {
        if (!deviceNumber.acceptableInput ||
                deviceNumber.text.trim().length === 0) {
            validationMessage.text = "Enter a numeric device number first.";
            return;
        }

        if (!appContext.startNewCalibrationSession(deviceNumber.text.trim())) {
            validationMessage.text = appContext.calibrationSessionStatus;
            return;
        }

        validationMessage.text = appContext.calibrationSessionStatus;
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 40
        spacing: 16

        Label {
            text: "Home"
            font.pixelSize: 20
            font.bold: true
            color: "#222222"
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: 10
        }

        Label {
            text: "Device number (required)"
            Layout.alignment: Qt.AlignHCenter
        }

        TextField {
            id: deviceNumber
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: 320
            placeholderText: "Enter aplha-numeric device number"
            text: appContext.calibrationDeviceNumber
            maximumLength: 32
            inputMethodHints: Qt.ImhDigitsOnly
            validator: RegularExpressionValidator {
                regularExpression: /^[a-zA-Z0-9]+$/
            }
        }

        RowLayout {
            Layout.alignment: Qt.AlignHCenter

            Button {
                text: "New Session"
                enabled: deviceNumber.acceptableInput &&
                         deviceNumber.text.trim().length > 0
                onClicked: root.startNewSession()
            }

            Label {
                id: validationMessage
                text: appContext.calibrationSessionStatus
                wrapMode: Text.WordWrap
                Layout.maximumWidth: 560
            }
        }

        GridLayout {
            Layout.alignment: Qt.AlignHCenter | Qt.AlignVStretch
            Layout.fillWidth: true
            Layout.fillHeight: true
            columnSpacing: Math.max(20, root.width * 0.1)
            rowSpacing: 40
            columns: 2

            NavButton {
                text: "UV Assembly Calibration"
                Layout.fillWidth: true
                enabled: deviceNumber.acceptableInput &&
                         deviceNumber.text.trim().length > 0
                onClicked: root.openCalibrationPage(
                    "qrc:/qt/qml/App/qml/pages/UVLaunchAssemblyPage.qml")
            }

            NavButton {
                text: "WFOV Assembly Calibration"
                Layout.fillWidth: true
                enabled: deviceNumber.acceptableInput &&
                         deviceNumber.text.trim().length > 0
                onClicked: root.openCalibrationPage(
                    "qrc:/qt/qml/App/qml/pages/WfovAssemblyPage.qml")
            }

            NavButton {
                text: "NFOV Assembly Calibration"
                Layout.fillWidth: true
                enabled: deviceNumber.acceptableInput &&
                         deviceNumber.text.trim().length > 0
                onClicked: root.openCalibrationPage(
                    "qrc:/qt/qml/App/qml/pages/NfovAssemblyPage.qml")
            }

            NavButton {
                text: "Head Assembly Calibration"
                Layout.fillWidth: true
                enabled: deviceNumber.acceptableInput &&
                         deviceNumber.text.trim().length > 0
                onClicked: root.openCalibrationPage(
                    "qrc:/qt/qml/App/qml/pages/HeadAssemblySelectionPage.qml")
            }

            NavButton {
                text: "Import / Export Calibration\nData"
                Layout.fillWidth: true
                onClicked: nav.push(
                    "qrc:/qt/qml/App/qml/pages/CalibrationDataPage.qml")
            }

            NavButton {
                Layout.alignment: Qt.AlignHCenter
                text: "Main Tabs Page"
                Layout.columnSpan: 2
                enabled: deviceNumber.acceptableInput &&
                         deviceNumber.text.trim().length > 0
                onClicked: root.openCalibrationPage(
                    "qrc:/qt/qml/App/qml/pages/MainTabsPage.qml")
            }
        }

        Item {
            Layout.fillHeight: true
        }
    }
}
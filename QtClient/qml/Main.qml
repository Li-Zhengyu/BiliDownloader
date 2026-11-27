import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import BiliDownloader 1.0

Window {
    id: root

    width: 1060
    height: 780
    minimumWidth: 400
    minimumHeight: 560
    visible: true
    title: "B站下载器"
    color: cBg

    readonly property color cBg: "#0e1015"
    readonly property color cCard: "#161a22"
    readonly property color cCardSoft: "#12151c"
    readonly property color cInput: "#1d2230"
    readonly property color cBorder: "#252b38"
    readonly property color cText: "#e9ecf4"
    readonly property color cSub: "#8a93a8"
    readonly property color cAccent: "#fb7299"
    readonly property color cAccentDeep: "#e15f85"

    readonly property bool wide: width >= 820

    property var info: null
    property string statusText: "粘贴视频链接或 BV 号，点击解析"
    property bool statusError: false

    ListModel { id: pageModel }

    function formatDuration(seconds) {
        seconds = Math.max(0, Math.floor(seconds || 0));
        var h = Math.floor(seconds / 3600);
        var m = Math.floor((seconds % 3600) / 60);
        var s = seconds % 60;
        var pad = function (n) { return n < 10 ? "0" + n : "" + n; };
        return h > 0 ? h + ":" + pad(m) + ":" + pad(s) : pad(m) + ":" + pad(s);
    }

    function coverUrl(pic) {
        if (!pic) return "";
        return pic.indexOf("//") === 0 ? "https:" + pic : pic;
    }

    function setStatus(text, isError) {
        root.statusText = text;
        root.statusError = !!isError;
    }

    function toast(text) {
        toastText.text = text;
        toastBox.opacity = 1;
        toastTimer.restart();
    }

    function doParse() {
        var text = urlField.text.trim();
        if (text.length === 0) {
            toast("请输入视频链接或 BV 号");
            return;
        }
        setStatus("正在解析视频信息…", false);
        BiliClient.parse(text);
    }

    function selectedPages() {
        var arr = [];
        for (var i = 0; i < pageModel.count; i++) {
            var p = pageModel.get(i);
            if (p.checked)
                arr.push({ bvid: p.bvid, cid: p.cid, part: p.part });
        }
        return arr;
    }

    function startDownload() {
        if (!root.info) {
            toast("请先解析视频");
            return;
        }
        var pages = root.selectedPages();
        if (pages.length === 0) {
            toast("请至少选择一个分P");
            return;
        }
        DownloadManager.enqueue(root.info, pages, AppSettings.mode);
        toast("已加入下载队列 · " + pages.length + " 个任务");
        taskPopup.open();
    }

    function applyInfo(data) {
        root.info = data;
        pageModel.clear();
        var list = (data.series && data.series.length > 0) ? data.series : (data.pages || []);
        for (var i = 0; i < list.length; i++) {
            var p = list[i];
            pageModel.append({
                bvid: p.bvid || "",
                cid: p.cid || 0,
                part: p.part || ("P" + (i + 1)),
                duration: p.duration || 0,
                checked: true
            });
        }
        var count = list.length;
        var kind = (data.series && data.series.length > 0) ? "合集" : "分P";
        setStatus("解析成功，共 " + count + " 个" + kind + "，选择后即可开始下载", false);
    }

    function setAllChecked(checked) {
        for (var i = 0; i < pageModel.count; i++)
            pageModel.setProperty(i, "checked", checked);
    }

    Connections {
        target: BiliClient
        function onParsed(data) { root.applyInfo(data); }
        function onFailed(message) {
            root.setStatus(message, true);
            toast(message);
        }
        function onLoginMessage(message, error) { root.toast(message); }
    }

    Connections {
        target: DownloadManager
        function onTaskFinished(title, path) { root.toast("下载完成 · " + title); }
        function onTaskFailed(title, error) { root.toast("下载失败 · " + title + " · " + error); }
    }

    Timer {
        id: toastTimer
        interval: 2400
        onTriggered: toastBox.opacity = 0
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // ================= 顶栏 =================
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 60
            color: cCardSoft

            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: cBorder
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 18
                anchors.rightMargin: 18
                spacing: 12

                Rectangle {
                    width: 32
                    height: 32
                    radius: 10
                    gradient: Gradient {
                        GradientStop { position: 0.0; color: "#fb7299" }
                        GradientStop { position: 1.0; color: "#ff9db8" }
                    }
                    Text {
                        anchors.centerIn: parent
                        text: "B"
                        color: "#ffffff"
                        font.pixelSize: 19
                        font.bold: true
                    }
                }

                ColumnLayout {
                    spacing: 0
                    Text {
                        text: "B站下载器"
                        color: cText
                        font.pixelSize: 16
                        font.bold: true
                    }
                    Text {
                        text: "Qt 重构版 2.0.0"
                        color: cSub
                        font.pixelSize: 11
                    }
                }

                Item { Layout.fillWidth: true }

                Rectangle {
                    width: Math.max(76, loginLabel.implicitWidth + 24)
                    height: 30
                    radius: 15
                    color: "#1c2130"
                    border.color: BiliClient.loggedIn ? cAccent : cBorder
                    Text {
                        id: loginLabel
                        anchors.centerIn: parent
                        text: BiliClient.loggedIn ? BiliClient.userName : "登录"
                        color: BiliClient.loggedIn ? cAccent : cSub
                        font.pixelSize: 11
                        elide: Text.ElideRight
                        width: Math.min(implicitWidth, 110)
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: loginPopup.open()
                    }
                }

                Rectangle {
                    width: 76
                    height: 30
                    radius: 15
                    color: "#1c2130"
                    border.color: cBorder
                    Text {
                        anchors.centerIn: parent
                        text: "任务 " + DownloadManager.activeCount
                        color: DownloadManager.activeCount > 0 ? cAccent : cSub
                        font.pixelSize: 11
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: taskPopup.open()
                    }
                }

                Rectangle {
                    width: 84
                    height: 30
                    radius: 15
                    visible: root.wide
                    color: "#1c2130"
                    border.color: cBorder
                    Text {
                        anchors.centerIn: parent
                        text: BiliClient.busy ? "解析中…" : "在线接口"
                        color: BiliClient.busy ? cAccent : cSub
                        font.pixelSize: 11
                    }
                }
            }
        }

        // ================= 内容 =================
        ScrollView {
            id: scroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: availableWidth
            ScrollBar.vertical.policy: ScrollBar.AsNeeded

            ColumnLayout {
                width: Math.min(scroll.availableWidth - 32, 1000)
                x: Math.max(16, (scroll.availableWidth - width) / 2)
                spacing: 14

                Item { Layout.preferredHeight: 8 }

                // ---------- 解析卡片 ----------
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: parseCol.implicitHeight + 36
                    color: cCard
                    radius: 14
                    border.color: cBorder
                    border.width: 1

                    ColumnLayout {
                        id: parseCol
                        x: 18
                        y: 18
                        width: parent.width - 36
                        spacing: 10

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10

                            Rectangle {
                                Layout.fillWidth: true
                                height: 46
                                radius: 10
                                color: cInput
                                border.color: urlField.activeFocus ? cAccent : cBorder
                                border.width: 1

                                TextField {
                                    id: urlField
                                    anchors.fill: parent
                                    anchors.leftMargin: 14
                                    anchors.rightMargin: 14
                                    background: null
                                    color: cText
                                    font.pixelSize: 14
                                    placeholderText: "粘贴视频链接 / BV 号 / b23.tv 短链"
                                    placeholderTextColor: cSub
                                    selectByMouse: true
                                    onAccepted: root.doParse()
                                }
                            }

                            Rectangle {
                                width: 96
                                height: 46
                                radius: 10
                                color: BiliClient.busy ? "#3a2a31" : (parseHover.hovered ? cAccentDeep : cAccent)

                                Text {
                                    anchors.centerIn: parent
                                    text: BiliClient.busy ? "解析中…" : "解析"
                                    color: "#ffffff"
                                    font.pixelSize: 14
                                    font.bold: true
                                }

                                HoverHandler { id: parseHover }

                                MouseArea {
                                    anchors.fill: parent
                                    enabled: !BiliClient.busy
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.doParse()
                                }
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            text: root.statusText
                            color: root.statusError ? "#ff7b8a" : cSub
                            font.pixelSize: 12
                            wrapMode: Text.Wrap
                        }
                    }
                }

                // ---------- 视频信息卡片 ----------
                Rectangle {
                    Layout.fillWidth: true
                    visible: root.info !== null
                    Layout.preferredHeight: visible ? infoCol.implicitHeight + 36 : 0
                    color: cCard
                    radius: 14
                    border.color: cBorder
                    border.width: 1

                    ColumnLayout {
                        id: infoCol
                        x: 18
                        y: 18
                        width: parent.width - 36
                        spacing: 16

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 14

                            Rectangle {
                                Layout.preferredWidth: root.wide ? 208 : 132
                                Layout.preferredHeight: Layout.preferredWidth * 9 / 16
                                radius: 10
                                color: cInput
                                clip: true

                                Image {
                                    anchors.fill: parent
                                    source: root.info ? root.coverUrl(root.info.pic) : ""
                                    fillMode: Image.PreserveAspectCrop
                                    asynchronous: true
                                    cache: true
                                    sourceSize.width: 480
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                Text {
                                    Layout.fillWidth: true
                                    text: root.info ? root.info.title : ""
                                    color: cText
                                    font.pixelSize: root.wide ? 17 : 15
                                    font.bold: true
                                    wrapMode: Text.Wrap
                                    maximumLineCount: 2
                                    elide: Text.ElideRight
                                }

                                Text {
                                    Layout.fillWidth: true
                                    text: {
                                        if (!root.info) return "";
                                        var pages = root.info.pages ? root.info.pages.length : 0;
                                        return "UP：" + (root.info.owner || "未知")
                                                + "  ·  " + root.formatDuration(root.info.duration)
                                                + "  ·  共 " + pages + " P";
                                    }
                                    color: cSub
                                    font.pixelSize: 12
                                    elide: Text.ElideRight
                                }

                                RowLayout {
                                    spacing: 8
                                    Rectangle {
                                        width: 56
                                        height: 22
                                        radius: 11
                                        color: "#2a1b22"
                                        Text {
                                            anchors.centerIn: parent
                                            text: "BV 号"
                                            color: cAccent
                                            font.pixelSize: 10
                                        }
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        text: root.info ? root.info.bvid : ""
                                        color: cSub
                                        font.pixelSize: 11
                                        elide: Text.ElideRight
                                    }
                                }
                            }
                        }

                        // 画质
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            Text {
                                text: "画质"
                                color: cSub
                                font.pixelSize: 12
                            }

                            Flow {
                                Layout.fillWidth: true
                                spacing: 8

                                Repeater {
                                    model: [
                                        { label: "8K", value: 127, vip: true },
                                        { label: "4K", value: 120, vip: true },
                                        { label: "1080P60", value: 116, vip: true },
                                        { label: "1080P", value: 80, vip: false },
                                        { label: "720P", value: 64, vip: false },
                                        { label: "480P", value: 32, vip: false },
                                        { label: "360P", value: 16, vip: false }
                                    ]

                                    delegate: Rectangle {
                                        width: chipLabel.implicitWidth + 26
                                        height: 32
                                        radius: 16
                                        color: AppSettings.quality === modelData.value ? cAccent : cInput
                                        border.color: AppSettings.quality === modelData.value ? cAccent : cBorder

                                        Text {
                                            id: chipLabel
                                            anchors.centerIn: parent
                                            text: modelData.label + (modelData.vip ? "  VIP" : "")
                                            color: AppSettings.quality === modelData.value ? "#ffffff" : (modelData.vip ? cSub : cText)
                                            font.pixelSize: 12
                                        }

                                        MouseArea {
                                            anchors.fill: parent
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: AppSettings.quality = modelData.value
                                        }
                                    }
                                }
                            }
                        }

                        // 下载类型
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            Text {
                                text: "下载内容"
                                color: cSub
                                font.pixelSize: 12
                            }

                            Flow {
                                Layout.fillWidth: true
                                spacing: 8

                                Repeater {
                                    model: [
                                        { label: "视频", value: 0 },
                                        { label: "仅音频", value: 1 },
                                        { label: "仅字幕", value: 2 },
                                        { label: "合集打包", value: 3 }
                                    ]

                                    delegate: Rectangle {
                                        width: modeLabel.implicitWidth + 30
                                        height: 32
                                        radius: 16
                                        color: AppSettings.mode === modelData.value ? "#2b2030" : cInput
                                        border.color: AppSettings.mode === modelData.value ? cAccent : cBorder

                                        Text {
                                            id: modeLabel
                                            anchors.centerIn: parent
                                            text: modelData.label
                                            color: AppSettings.mode === modelData.value ? cAccent : cText
                                            font.pixelSize: 12
                                        }

                                        MouseArea {
                                            anchors.fill: parent
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: AppSettings.mode = modelData.value
                                        }
                                    }
                                }
                            }
                        }

                        // 下载按钮
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12

                            Rectangle {
                                width: 132
                                height: 44
                                radius: 12
                                color: downloadHover.hovered ? cAccentDeep : cAccent

                                Text {
                                    anchors.centerIn: parent
                                    text: "开始下载"
                                    color: "#ffffff"
                                    font.pixelSize: 14
                                    font.bold: true
                                }

                                HoverHandler { id: downloadHover }

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.startDownload()
                                }
                            }

                            Text {
                                Layout.fillWidth: true
                                text: "保存到：" + AppSettings.displayOutputDir
                                color: cSub
                                font.pixelSize: 11
                                elide: Text.ElideMiddle
                            }
                        }
                    }
                }

                // ---------- 分P / 合集 ----------
                Rectangle {
                    Layout.fillWidth: true
                    visible: pageModel.count > 1
                    Layout.preferredHeight: visible ? pageCol.implicitHeight + 32 : 0
                    color: cCard
                    radius: 14
                    border.color: cBorder
                    border.width: 1

                    ColumnLayout {
                        id: pageCol
                        x: 16
                        y: 16
                        width: parent.width - 32
                        spacing: 10

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10

                            Text {
                                Layout.fillWidth: true
                                text: (root.info && root.info.series && root.info.series.length > 0 ? "合集" : "分P")
                                      + "  ·  共 " + pageModel.count + " 个"
                                color: cText
                                font.pixelSize: 13
                                font.bold: true
                            }

                            Text {
                                text: "全选"
                                color: cAccent
                                font.pixelSize: 12
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.setAllChecked(true)
                                }
                            }

                            Text {
                                text: "清空"
                                color: cSub
                                font.pixelSize: 12
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.setAllChecked(false)
                                }
                            }
                        }

                        ListView {
                            id: pageList
                            Layout.fillWidth: true
                            Layout.preferredHeight: Math.min(pageModel.count * 50, 320)
                            clip: true
                            model: pageModel
                            spacing: 6
                            boundsBehavior: Flickable.StopAtBounds
                            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                            delegate: Rectangle {
                                width: pageList.width
                                height: 44
                                radius: 8
                                color: checked ? "#1f2431" : cCardSoft
                                border.color: checked ? "#3a4152" : "transparent"
                                border.width: 1

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 10
                                    anchors.rightMargin: 12
                                    spacing: 10

                                    Rectangle {
                                        width: 18
                                        height: 18
                                        radius: 5
                                        color: checked ? cAccent : "transparent"
                                        border.color: checked ? cAccent : "#4a5265"
                                        border.width: 1

                                        Text {
                                            anchors.centerIn: parent
                                            visible: checked
                                            text: "✓"
                                            color: "#ffffff"
                                            font.pixelSize: 11
                                            font.bold: true
                                        }
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        text: "P" + (index + 1) + "  " + part
                                        color: cText
                                        font.pixelSize: 12
                                        elide: Text.ElideRight
                                    }

                                    Text {
                                        text: root.formatDuration(duration)
                                        color: cSub
                                        font.pixelSize: 11
                                    }
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: pageModel.setProperty(index, "checked", !checked)
                                }
                            }
                        }
                    }
                }

                Item { Layout.preferredHeight: 10 }
            }
        }

        // ================= 底栏 =================
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 46
            color: cCardSoft

            Rectangle {
                anchors.top: parent.top
                width: parent.width
                height: 1
                color: cBorder
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 18
                anchors.rightMargin: 18
                spacing: 10

                Text {
                    Layout.fillWidth: true
                    text: "保存目录：" + AppSettings.displayOutputDir
                    color: cSub
                    font.pixelSize: 11
                    elide: Text.ElideMiddle
                }

                Rectangle {
                    width: 62
                    height: 28
                    radius: 14
                    color: settingsHover.hovered ? "#252b38" : "transparent"
                    border.color: cBorder

                    Text {
                        anchors.centerIn: parent
                        text: "设置"
                        color: cSub
                        font.pixelSize: 11
                    }

                    HoverHandler { id: settingsHover }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: settingsPopup.open()
                    }
                }

                Rectangle {
                    width: 78
                    height: 28
                    radius: 14
                    color: openHover.hovered ? "#252b38" : "transparent"
                    border.color: cBorder

                    Text {
                        anchors.centerIn: parent
                        text: "打开目录"
                        color: cSub
                        font.pixelSize: 11
                    }

                    HoverHandler { id: openHover }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: AppSettings.openOutputDir()
                    }
                }
            }
        }
    }

    // ================= 提示浮层 =================
    Rectangle {
        id: toastBox
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 62
        width: Math.min(560, toastText.implicitWidth + 44)
        height: 38
        radius: 19
        color: "#e6242936"
        border.color: "#323a4b"
        opacity: 0
        visible: opacity > 0

        Behavior on opacity {
            NumberAnimation { duration: 180 }
        }

        Text {
            id: toastText
            anchors.centerIn: parent
            color: "#ffffff"
            font.pixelSize: 12
        }
    }

    // ================= 任务队列 =================
    Popup {
        id: taskPopup
        width: Math.min(root.width - 32, 680)
        height: Math.min(root.height - 90, 620)
        anchors.centerIn: parent
        modal: true
        padding: 18
        background: Rectangle {
            color: cCard
            radius: 14
            border.color: cBorder
        }

        contentItem: ColumnLayout {
            spacing: 12

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                Text {
                    Layout.fillWidth: true
                    text: "下载任务"
                    color: cText
                    font.pixelSize: 16
                    font.bold: true
                }

                Text {
                    text: "清理已结束"
                    color: cAccent
                    font.pixelSize: 12
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: DownloadManager.clearFinished()
                    }
                }

                Text {
                    text: "关闭"
                    color: cSub
                    font.pixelSize: 12
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: taskPopup.close()
                    }
                }
            }

            Text {
                Layout.fillWidth: true
                visible: DownloadManager.count === 0
                text: "还没有下载任务"
                color: cSub
                font.pixelSize: 12
                horizontalAlignment: Text.AlignHCenter
                topPadding: 40
            }

            ListView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 8
                model: DownloadManager
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                delegate: Rectangle {
                    width: ListView.view.width
                    height: 74
                    radius: 10
                    color: cCardSoft
                    border.color: cBorder

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 10
                        spacing: 6

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            Text {
                                Layout.fillWidth: true
                                text: title
                                color: cText
                                font.pixelSize: 12
                                elide: Text.ElideRight
                            }

                            Text {
                                text: stateText
                                color: state === 2 ? "#69d08a" : (state === 3 ? "#ff7b8a" : cSub)
                                font.pixelSize: 11
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 5
                            radius: 2.5
                            color: "#252b38"

                            Rectangle {
                                width: parent.width * Math.max(0, Math.min(1, progress))
                                height: parent.height
                                radius: parent.radius
                                color: state === 2 ? "#69d08a" : cAccent
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            Text {
                                Layout.fillWidth: true
                                text: (state === 3 ? error : step) + (speedText ? "  ·  " + speedText : "")
                                color: state === 3 ? "#ff7b8a" : cSub
                                font.pixelSize: 10
                                elide: Text.ElideRight
                            }

                            Text {
                                visible: state === 0 || state === 1 || state === 3 || state === 4
                                text: (state === 3 || state === 4) ? "重试" : "取消"
                                color: (state === 3 || state === 4) ? cAccent : cSub
                                font.pixelSize: 11
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        if (state === 3 || state === 4)
                                            DownloadManager.retry(index);
                                        else
                                            DownloadManager.cancel(index);
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // ================= 登录 =================
    Popup {
        id: loginPopup
        width: Math.min(root.width - 40, 440)
        height: loginCol.implicitHeight + 40
        anchors.centerIn: parent
        modal: true
        padding: 20
        background: Rectangle {
            color: cCard
            radius: 14
            border.color: cBorder
        }

        contentItem: ColumnLayout {
            id: loginCol
            spacing: 14

            RowLayout {
                Layout.fillWidth: true
                Text {
                    Layout.fillWidth: true
                    text: "账号登录"
                    color: cText
                    font.pixelSize: 16
                    font.bold: true
                }
                Text {
                    text: "关闭"
                    color: cSub
                    font.pixelSize: 12
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: loginPopup.close()
                    }
                }
            }

            Text {
                Layout.fillWidth: true
                visible: BiliClient.loggedIn
                text: "已登录：" + BiliClient.userName
                color: cText
                font.pixelSize: 13
                wrapMode: Text.Wrap
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 40
                radius: 10
                visible: BiliClient.loggedIn
                color: cInput
                border.color: cBorder
                Text {
                    anchors.centerIn: parent
                    text: "退出登录"
                    color: "#ff7b8a"
                    font.pixelSize: 12
                }
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: BiliClient.logout()
                }
            }

            RowLayout {
                Layout.fillWidth: true
                visible: !BiliClient.loggedIn
                spacing: 16

                Rectangle {
                    Layout.preferredWidth: 168
                    Layout.preferredHeight: 168
                    radius: 10
                    color: "#ffffff"
                    border.color: cBorder
                    clip: true

                    Image {
                        anchors.fill: parent
                        anchors.margins: 6
                        source: BiliClient.qrImageUrl
                        fillMode: Image.PreserveAspectFit
                        asynchronous: true
                        visible: BiliClient.qrImageUrl.length > 0
                    }

                    Text {
                        anchors.centerIn: parent
                        visible: BiliClient.qrImageUrl.length === 0
                        text: BiliClient.qrWaiting ? "加载中…" : "点击下方按钮获取二维码"
                        color: "#8a93a8"
                        font.pixelSize: 11
                        width: parent.width - 20
                        wrapMode: Text.Wrap
                        horizontalAlignment: Text.AlignHCenter
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    Text {
                        Layout.fillWidth: true
                        text: BiliClient.qrStatusText.length > 0 ? BiliClient.qrStatusText : "扫码登录后可下载更高画质"
                        color: cSub
                        font.pixelSize: 12
                        wrapMode: Text.Wrap
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 38
                        radius: 10
                        color: qrHover.hovered ? cAccentDeep : cAccent
                        Text {
                            anchors.centerIn: parent
                            text: BiliClient.qrWaiting ? "刷新二维码" : "二维码登录"
                            color: "#ffffff"
                            font.pixelSize: 12
                            font.bold: true
                        }
                        HoverHandler { id: qrHover }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: BiliClient.startQrLogin()
                        }
                    }
                }
            }

            Text {
                Layout.fillWidth: true
                visible: !BiliClient.loggedIn
                text: "或粘贴浏览器 Cookie / SESSDATA"
                color: cSub
                font.pixelSize: 11
            }

            RowLayout {
                Layout.fillWidth: true
                visible: !BiliClient.loggedIn
                spacing: 10

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 40
                    radius: 10
                    color: cInput
                    border.color: cBorder

                    TextField {
                        id: cookieField
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        background: null
                        color: cText
                        font.pixelSize: 12
                        placeholderText: "SESSDATA=...; bili_jct=..."
                        placeholderTextColor: cSub
                        selectByMouse: true
                    }
                }

                Rectangle {
                    Layout.preferredWidth: 72
                    Layout.preferredHeight: 40
                    radius: 10
                    color: cInput
                    border.color: cBorder

                    Text {
                        anchors.centerIn: parent
                        text: "登录"
                        color: cText
                        font.pixelSize: 12
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (!BiliClient.loginWithCookie(cookieField.text))
                                root.toast("Cookie 无效，请检查 SESSDATA");
                            else
                                cookieField.text = "";
                        }
                    }
                }
            }
        }
    }

    // ================= 设置 =================
    Popup {
        id: settingsPopup
        width: Math.min(root.width - 40, 460)
        height: settingsCol.implicitHeight + 40
        anchors.centerIn: parent
        modal: true
        padding: 20
        background: Rectangle {
            color: cCard
            radius: 14
            border.color: cBorder
        }

        contentItem: ColumnLayout {
            id: settingsCol
            spacing: 14

            RowLayout {
                Layout.fillWidth: true
                Text {
                    Layout.fillWidth: true
                    text: "设置"
                    color: cText
                    font.pixelSize: 16
                    font.bold: true
                }
                Text {
                    text: "关闭"
                    color: cSub
                    font.pixelSize: 12
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: settingsPopup.close()
                    }
                }
            }

            Text {
                Layout.fillWidth: true
                text: "保存目录"
                color: cSub
                font.pixelSize: 12
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 40
                radius: 10
                color: cInput
                border.color: cBorder

                TextField {
                    id: dirField
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    background: null
                    color: cText
                    font.pixelSize: 12
                    text: AppSettings.displayOutputDir
                    readOnly: AppSettings.displayOutputDir !== AppSettings.outputDir
                    selectByMouse: true
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                Rectangle {
                    Layout.preferredWidth: 96
                    Layout.preferredHeight: 36
                    radius: 10
                    color: cAccent
                    Text {
                        anchors.centerIn: parent
                        text: "保存目录"
                        color: "#ffffff"
                        font.pixelSize: 12
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (AppSettings.displayOutputDir === AppSettings.outputDir) {
                                AppSettings.outputDir = dirField.text.trim();
                                root.toast("保存目录已更新");
                            }
                        }
                    }
                }

                Rectangle {
                    Layout.preferredWidth: 96
                    Layout.preferredHeight: 36
                    radius: 10
                    color: cInput
                    border.color: cBorder
                    Text {
                        anchors.centerIn: parent
                        text: "打开目录"
                        color: cText
                        font.pixelSize: 12
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: AppSettings.openOutputDir()
                    }
                }
            }

            Text {
                Layout.fillWidth: true
                text: "同时下载数"
                color: cSub
                font.pixelSize: 12
            }

            Flow {
                Layout.fillWidth: true
                spacing: 8

                Repeater {
                    model: [1, 2, 3, 4]
                    delegate: Rectangle {
                        width: 52
                        height: 32
                        radius: 16
                        color: AppSettings.maxParallel === modelData ? cAccent : cInput
                        border.color: AppSettings.maxParallel === modelData ? cAccent : cBorder
                        Text {
                            anchors.centerIn: parent
                            text: "" + modelData
                            color: AppSettings.maxParallel === modelData ? "#ffffff" : cText
                            font.pixelSize: 12
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: AppSettings.maxParallel = modelData
                        }
                    }
                }
            }

            Text {
                Layout.fillWidth: true
                text: "版本 2.0.0 · Qt 重构版"
                color: cSub
                font.pixelSize: 10
            }
        }
    }
}

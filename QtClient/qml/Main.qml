import QtQuick
import QtQuick.Window
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import BiliDownloader 1.0

Window {
    id: root

    width: isAndroid ? 360 : (AppSettings.windowWidth > 0 ? AppSettings.windowWidth
                                                          : Math.min(1060, Screen.width * 0.92))
    height: isAndroid ? 800 : (AppSettings.windowHeight > 0 ? AppSettings.windowHeight
                                                            : Math.min(780, Screen.height * 0.9))
    minimumWidth: 400
    minimumHeight: 560
    visible: true
    title: "B站下载器"
    color: cBg

    onClosing: {
        if (Qt.platform.os !== "android")
            AppSettings.saveWindowSize(width, height);
    }
    onActiveChanged: {
        AppSettings.setAppVisible(active);
        if (!active)
            root.saveSession();
        else {
            if (root.isAndroid)
                Qt.callLater(root.refreshBatteryState);
            Qt.callLater(root.checkClipboard);
        }
    }

    // 主题：0 跟随系统，1 深色，2 浅色
    readonly property bool dark: AppSettings.themeMode === 1
                                 || (AppSettings.themeMode === 0
                                     && Application.styleHints.colorScheme === Qt.Dark)

    readonly property color cBg: dark ? "#0b0e14" : "#eef2f9"
    readonly property color cCard: dark ? "#d61a1f2b" : "#e8ffffff"
    readonly property color cCardSoft: dark ? "#b3121520" : "#bdf5f7fb"
    readonly property color cInput: dark ? "#a61d2230" : "#b8e9edf5"
    readonly property color cBorder: dark ? "#2c3446" : "#d6deec"
    readonly property color cText: dark ? "#e9ecf4" : "#1b1f27"
    readonly property color cSub: dark ? "#8a93a8" : "#68718a"
    readonly property color cAccent: "#fb7299"
    readonly property color cAccentDeep: dark ? "#e15f85" : "#e8578a"
    readonly property color cChip: dark ? "#1c2130" : "#e9edf5"
    readonly property color cHover: dark ? "#252b38" : "#e2e7f1"
    readonly property color cTrack: dark ? "#252b38" : "#e2e7f1"
    readonly property color cSelect: dark ? "#1f2431" : "#fde8ee"
    readonly property color cSelectBorder: dark ? "#3a4152" : "#f6b3c5"
    readonly property color cCheckBorder: dark ? "#4a5265" : "#b9c2d4"
    readonly property color cToastBg: dark ? "#e6242936" : "#f2ffffff"
    readonly property color cToastBorder: dark ? "#323a4b" : "#dbe1ec"

    readonly property bool wide: width >= 820
    readonly property bool compact: width < 560
    readonly property bool isAndroid: Qt.platform.os === "android"

    property var info: null
    property var subtitleLangs: []
    property string subtitleLang: ""
    property bool pageGridView: false
    property var groupStatsMap: ({})
    property var groupCollapsed: ({})
    property int tourStep: -1
    readonly property var tourSteps: [
        { target: "parseCard", title: "粘贴即解析", desc: "把视频链接、BV 号或 App 分享文本粘贴到这里，点击右侧「解析」。" },
        { target: "parseButton", title: "一键解析", desc: "解析后会自动勾选当前分P；合集可以多选后一起下载。" },
        { target: "tutorialButton", title: "隐藏技巧都在教程里", desc: "长按分P预览、宫格滑动多选、搜索定位等都在这里。" },
        { target: "taskButton", title: "任务与通知", desc: "任务支持暂停、重试、播放；后台下载时通知栏会显示进度。" }
    ]

    onTourStepChanged: {
        if (tourStep >= 0)
            Qt.callLater(root.layoutTour);
    }
    onWidthChanged: {
        if (tourStep >= 0)
            Qt.callLater(root.layoutTour);
    }
    onHeightChanged: {
        if (tourStep >= 0)
            Qt.callLater(root.layoutTour);
    }

    function refreshGroupStats() {
        groupStatsMap = DownloadManager.groupStats();
    }

    function tourTargetItem(name) {
        switch (name) {
        case "parseCard": return parseCard;
        case "parseButton": return parseButton;
        case "tutorialButton": return tutorialButton;
        case "taskButton": return taskButton;
        }
        return null;
    }

    function startTour() {
        root.tourStep = 0;
        Qt.callLater(root.layoutTour);
    }

    function nextTourStep() {
        if (root.tourStep + 1 >= root.tourSteps.length) {
            root.finishTour();
            return;
        }
        root.tourStep++;
        Qt.callLater(root.layoutTour);
    }

    function finishTour() {
        root.tourStep = -1;
        AppSettings.tourDone = true;
    }

    function layoutTour() {
        if (root.tourStep < 0 || root.tourStep >= root.tourSteps.length)
            return;
        var item = root.tourTargetItem(root.tourSteps[root.tourStep].target);
        if (!item)
            return;
        var pt = item.mapToItem(tourOverlay, 0, 0);
        tourHole.x = pt.x - 6;
        tourHole.y = pt.y - 6;
        tourHole.width = item.width + 12;
        tourHole.height = item.height + 12;
        var cardH = tourCard.height;
        var below = pt.y + item.height + 14;
        var y = (below + cardH <= root.height - 16) ? below
                                                    : Math.max(16, pt.y - cardH - 14);
        tourCard.x = Math.min(Math.max(16, pt.x),
                              Math.max(16, root.width - tourCard.width - 16));
        tourCard.y = y;
    }

    function toggleGroup(name) {
        var copy = {};
        var has = false;
        for (var k in groupCollapsed) {
            if (k === name) {
                has = true;
                continue;
            }
            copy[k] = true;
        }
        if (!has)
            copy[name] = true;
        groupCollapsed = copy;
    }
    property string statusText: "粘贴视频链接或 BV 号，点击解析"
    property bool statusError: false
    property bool batteryOk: true

    function refreshBatteryState() {
        if (isAndroid)
            batteryOk = AppSettings.isBatteryUnrestricted();
    }

    property string latestVersion: ""
    property string latestUrl: ""
    property string latestNotes: ""
    property bool forceUpdate: false
    /// 本次更新是否带可直接下载的安装包（否则只能打开发布页）
    property bool updateHasInstaller: true
    // 更新状态：0 未开始 1 下载中 2 待安装 3 下载失败
    property int updateState: 0
    property int updatePercent: 0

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

    function handleShared(text) {
        if (!text)
            return;
        urlField.text = text;
        toast("已接收分享内容，正在解析…");
        Qt.callLater(function () { root.doParse(); });
    }

    function looksLikeBiliLink(text) {
        if (!text)
            return false;
        var t = text.toLowerCase();
        return t.indexOf("b23.tv") >= 0 || t.indexOf("bilibili.com") >= 0
                || t.indexOf("bili2233.cn") >= 0
                || /BV[0-9A-Za-z]{10}/.test(text) || /\bav\d+/.test(t);
    }

    // 切回应用时，从剪贴板识别 B 站链接并填入输入框（不自动解析）
    function checkClipboard() {
        var text = AppSettings.clipboardText();
        if (!text || !root.looksLikeBiliLink(text))
            return;
        text = text.trim();
        if (text === urlField.text.trim())
            return;
        urlField.text = text;
        setStatus("已从剪贴板填入链接，点击「解析」即可下载", false);
        toast("已从剪贴板识别到链接");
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

    /// 视频号解析结果：只有一条视频，直接给出下载入口
    function applySphInfo(data) {
        root.subtitleLangs = [];
        root.subtitleLang = "";
        pageModel.clear();
        pageModel.append({
            bvid: data.sphId || "",
            cid: 0,
            part: "视频",
            duration: 0,
            cover: data.cover || "",
            downloaded: DownloadManager.isDownloaded(data.sphId || "", 0, ""),
            checked: true
        });
        var hasVideo = data.hasVideo === true;
        setStatus(hasVideo
                  ? "解析成功 · 视频号视频，可直接下载"
                  : "已解析出视频号内容，但未取得视频地址", !hasVideo);
        Qt.callLater(function () {
            if (root.compact && infoCard.visible)
                scroll.contentItem.contentY = Math.max(0, infoCard.y - 8);
        });
        root.saveSession();
    }

    function startSphDownload() {
        if (!root.info || root.info.platform !== "sph") {
            toast("请先解析视频号链接");
            return;
        }
        if (root.info.hasVideo !== true) {
            if (!BiliClient.sphLoggedIn) {
                toast("视频号视频需要先登录腾讯元宝，去「设置 → 视频号解析」");
                return;
            }
            toast("该视频未取得可下载地址，可能已删除或受限");
            return;
        }
        var pages = [{
            bvid: root.info.sphId || "",
            cid: 0,
            part: "视频"
        }];
        DownloadManager.enqueue(root.info, pages, 1, "");
        toast("已加入下载队列 · 视频号视频");
        taskPopup.open();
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
        DownloadManager.enqueue(root.info, pages, AppSettings.mode, root.subtitleLang);
        toast("已加入下载队列 · " + pages.length + " 个分P");
        taskPopup.open();
    }

    function pickSubtitleLang(list) {
        if (!list || list.length === 0)
            return "";
        var i;
        var saved = AppSettings.subtitleLang || "";
        for (i = 0; i < list.length; i++) {
            if (list[i].lan === saved)
                return saved;
        }
        for (i = 0; i < list.length; i++) {
            if ((list[i].lan === "zh-Hans" || list[i].lan === "zh-CN") && !list[i].ai)
                return list[i].lan;
        }
        for (i = 0; i < list.length; i++) {
            if (list[i].lan === "ai-zh")
                return "ai-zh";
        }
        for (i = 0; i < list.length; i++) {
            if ((list[i].lan || "").indexOf("zh") === 0 && !list[i].ai)
                return list[i].lan;
        }
        return list[0].lan || "";
    }

    function applyInfo(data) {
        root.info = data;

        // 视频号：单条视频，无分P/画质概念，单独走一条展示与下载路径
        if (data.platform === "sph") {
            applySphInfo(data);
            return;
        }

        // 字幕语言选项跟随当前视频（合集以当前这一集为准）
        root.subtitleLangs = data.subtitleLangs || [];
        root.subtitleLang = root.pickSubtitleLang(root.subtitleLangs);
        pageModel.clear();
        var isSeries = data.series && data.series.length > 0;
        var list = isSeries ? data.series : (data.pages || []);
        var focusIndex = 0;
        var found = false;
        for (var i = 0; i < list.length; i++) {
            var p = list[i];
            var isCurrent = isSeries
                ? ((p.bvid && data.bvid && p.bvid === data.bvid)
                   || ((p.cid || 0) === (data.currentCid || 0)))
                : (i === ((data.currentPage || 1) - 1));
            if (isCurrent && !found) {
                focusIndex = i;
                found = true;
            }
            pageModel.append({
                bvid: p.bvid || "",
                cid: p.cid || 0,
                part: p.part || ("P" + (i + 1)),
                duration: p.duration || 0,
                cover: root.coverUrl(p.cover || data.pic || ""),
                downloaded: DownloadManager.isDownloaded(p.bvid || "", p.cid || 0,
                                                        p.part || ("P" + (i + 1))),
                checked: isCurrent
            });
        }
        var idx = focusIndex;
        Qt.callLater(function () {
            if (pageList.count > idx)
                pageList.positionViewAtIndex(idx, ListView.Center);
            if (pageGrid.count > idx)
                pageGrid.positionViewAtIndex(idx, GridView.Center);
            // 手机上解析成功后自动滚动到视频信息卡片
            if (root.compact && infoCard.visible)
                scroll.contentItem.contentY = Math.max(0, infoCard.y - 8);
        });
        var count = list.length;
        var kind = isSeries ? "合集" : "分P";
        setStatus("解析成功，共 " + count + " 个" + kind + "，选择后即可开始下载", false);
        root.saveSession();
    }

    // 进程被系统回收后，恢复上次解析结果与勾选
    function saveSession() {
        if (!root.info || pageModel.count === 0)
            return;
        var checked = [];
        for (var i = 0; i < pageModel.count; i++) {
            if (pageModel.get(i).checked)
                checked.push(i);
        }
        AppSettings.lastSessionJson = JSON.stringify({
            input: urlField.text,
            info: root.info,
            checked: checked,
            ts: Date.now()
        });
    }

    function restoreSession() {
        var raw = AppSettings.lastSessionJson;
        if (!raw)
            return false;
        try {
            var s = JSON.parse(raw);
            if (!s || !s.info)
                return false;
            if (Date.now() - (s.ts || 0) > 3 * 24 * 3600 * 1000)
                return false;
            root.applyInfo(s.info);
            urlField.text = s.input || "";
            var keep = {};
            var list = s.checked || [];
            for (var i = 0; i < list.length; i++)
                keep[list[i]] = true;
            for (var j = 0; j < pageModel.count; j++)
                pageModel.setProperty(j, "checked", keep[j] === true);
            setStatus("已恢复上次解析结果，可继续操作", false);
            root.saveSession();
            return true;
        } catch (e) {
            return false;
        }
    }

    function setAllChecked(checked) {
        for (var i = 0; i < pageModel.count; i++)
            pageModel.setProperty(i, "checked", checked);
        root.saveSession();
    }

    // 刷新各分P的「已下载」标记
    function refreshDownloadedFlags() {
        for (var i = 0; i < pageModel.count; i++) {
            var p = pageModel.get(i);
            var done = DownloadManager.isDownloaded(p.bvid, p.cid, p.part);
            if (p.downloaded !== done)
                pageModel.setProperty(i, "downloaded", done);
        }
    }

    // 按关键字定位分P（列表/宫格同步滚动）
    function locatePage(keyword) {
        var k = String(keyword || "").trim().toLowerCase();
        if (k.length === 0)
            return;
        for (var i = 0; i < pageModel.count; i++) {
            var p = pageModel.get(i);
            var hay = String(p.part || "").toLowerCase();
            if (hay.indexOf(k) >= 0) {
                if (pageList.count > i)
                    pageList.positionViewAtIndex(i, ListView.Center);
                if (pageGrid.count > i)
                    pageGrid.positionViewAtIndex(i, GridView.Center);
                root.toast("已定位到 P" + (i + 1) + "  " + p.part);
                return;
            }
        }
        root.toast("未找到包含「" + keyword + "」的分P");
    }

    // 长按分P → 弹出预览卡片，避免下错
    function showPreview(index) {
        if (index < 0 || index >= pageModel.count)
            return;
        previewPopup.pageIndex = index;
        previewPopup.open();
    }

    function openPreview(index) {
        if (!root.info || index < 0 || index >= pageModel.count)
            return;
        var p = pageModel.get(index);
        var bv = p.bvid || root.info.bvid || "";
        if (!bv) {
            root.toast("缺少视频编号，无法预览");
            return;
        }
        var isSeries = root.info.series && root.info.series.length > 0;
        var url = "https://www.bilibili.com/video/" + bv;
        if (!isSeries)
            url += "?p=" + (index + 1);
        AppSettings.openUrl(url);
        previewPopup.close();
    }

    // 应用内查看封面大图
    function openCoverViewer(url) {
        coverViewerImage.source = url || "";
        coverViewer.open();
    }

    function closeCoverViewer() {
        coverViewer.close();
    }

    // 只下载预览中的这一P
    function downloadPage(index) {
        if (!root.info || index < 0 || index >= pageModel.count)
            return;
        var p = pageModel.get(index);
        DownloadManager.enqueue(root.info,
                                [{ bvid: p.bvid, cid: p.cid, part: p.part }],
                                AppSettings.mode, root.subtitleLang);
        previewPopup.close();
        root.toast("已加入下载队列 · " + p.part);
        taskPopup.open();
    }

    Connections {
        target: BiliClient
        function onParsed(data) { root.applyInfo(data); }

        function onSphLoginMessage(message, error) { root.toast(message); }

        function onSphNeedLogin(info) {
            root.toast("视频号视频需要登录腾讯元宝后才能下载，去「设置 → 视频号解析」登录");
        }

        function onSphLoginChanged() {
            // 登录态变化：设置页文案是绑定表达式，会自动刷新
        }

        function onFailed(message) {
            root.setStatus(message, true);
            toast(message);
        }
        function onLoginMessage(message, error) { root.toast(message); }
        function onLoginChanged() {
            if (BiliClient.loggedIn)
                loginPopup.close();
        }
        function onSharedText(text) { root.handleShared(text); }
        function onUpdateFound(version, url, notes, forced) {
            root.latestVersion = version;
            root.latestUrl = url;
            root.latestNotes = notes;
            root.forceUpdate = forced;
            root.updateHasInstaller = BiliClient.updateHasInstaller();
            root.updateState = BiliClient.isUpdateReady() ? 2 : 0;
            root.updatePercent = BiliClient.isUpdateReady() ? 100 : 0;
            updatePopup.open();
            // 静默下载已自动开始，这里只在「仍在下载」时把状态切过去
            if (root.updateHasInstaller && BiliClient.isUpdateDownloading())
                root.updateState = 1;
        }
        function onUpdateNone() { root.toast("当前已是最新版本"); }
        function onUpdateFailed(message) { root.toast(message); }
        function onUpdateProgress(percent) {
            root.updatePercent = percent;
            if (root.updateState === 0)
                root.updateState = 1;
        }
        function onUpdateReady(path) {
            root.updatePercent = 100;
            root.updateState = 2;
        }
        function onUpdateDownloadFailed(message) {
            root.updateState = 3;
            root.toast(message);
        }
        function onUpdateInstallFailed(path) {
            // 安装包还在，只是没拉起安装器：提示路径并保持「立即安装」可重试
            root.updateState = 2;
            root.toast("无法拉起安装器，请手动安装：" + path);
        }
    }

    Connections {
        target: DownloadManager
        function onTaskFinished(title, path) { root.toast("下载完成 · " + title); }
        function onTaskFailed(title, error) { root.toast("下载失败 · " + title + " · " + error); }
        function onMessage(text, error) { root.toast(text); }
        function onCountsChanged() {
            root.refreshGroupStats();
            root.refreshDownloadedFlags();
        }
    }

    Timer {
        id: toastTimer
        interval: 2400
        onTriggered: toastBox.opacity = 0
    }

    FolderDialog {
        id: outputDirDialog
        title: "选择保存目录"
        currentFolder: "file:///" + AppSettings.outputDir
        onAccepted: {
            var path = decodeURIComponent(selectedFolder.toString().replace("file:///", ""));
            AppSettings.outputDir = path;
            root.toast("保存目录已更新");
        }
    }

    // ===== 亚克力风格背景 =====
    Item {
        anchors.fill: parent
        clip: true

        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0.0; color: root.dark ? "#0d1119" : "#f2f5fb" }
                GradientStop { position: 0.55; color: root.dark ? "#0b0e14" : "#ecf1fa" }
                GradientStop { position: 1.0; color: root.dark ? "#12131c" : "#e8edf8" }
            }
        }

        Image {
            width: 640
            height: 640
            x: -200
            y: -260
            source: "qrc:/resources/glow_pink.png"
            opacity: root.dark ? 0.55 : 0.38
        }

        Image {
            width: 720
            height: 720
            x: root.width - 470
            y: root.height * 0.30
            source: "qrc:/resources/glow_purple.png"
            opacity: root.dark ? 0.45 : 0.30
        }

        Image {
            width: 520
            height: 520
            x: -150
            y: root.height - 380
            source: "qrc:/resources/glow_cyan.png"
            opacity: root.dark ? 0.32 : 0.24
        }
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
                anchors.leftMargin: compact ? 12 : 18
                anchors.rightMargin: compact ? 12 : 18
                spacing: compact ? 6 : 12

                Image {
                    Layout.preferredWidth: compact ? 28 : 32
                    Layout.preferredHeight: compact ? 28 : 32
                    Layout.maximumWidth: compact ? 28 : 32
                    Layout.maximumHeight: compact ? 28 : 32
                    source: "qrc:/resources/appicon.png"
                    sourceSize.width: 96
                    sourceSize.height: 96
                    fillMode: Image.PreserveAspectFit
                    smooth: true
                    mipmap: true
                }

                ColumnLayout {
                    spacing: 0
                    Text {
                        text: "B站下载器"
                        color: cText
                        font.pixelSize: compact ? 14 : 16
                        font.bold: true
                    }
                    Text {
                        visible: !root.compact
                        text: "Qt 重构版 " + AppSettings.appVersion
                        color: cSub
                        font.pixelSize: 11
                    }
                }

                Item { Layout.fillWidth: true }

                Rectangle {
                    width: compact ? 58 : Math.max(76, loginLabel.implicitWidth + 24)
                    height: compact ? 28 : 30
                    radius: height / 2
                    color: cChip
                    border.color: BiliClient.loggedIn ? cAccent : cBorder
                    Text {
                        id: loginLabel
                        anchors.centerIn: parent
                        text: BiliClient.loggedIn ? BiliClient.userName : "登录"
                        color: BiliClient.loggedIn ? cAccent : cSub
                        font.pixelSize: compact ? 10 : 11
                        elide: Text.ElideRight
                        width: Math.min(implicitWidth, compact ? 44 : 110)
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: loginPopup.open()
                    }
                }

                Rectangle {
                    id: tutorialButton
                    width: compact ? 50 : 76
                    height: compact ? 28 : 30
                    radius: height / 2
                    color: cChip
                    border.color: cBorder
                    Text {
                        anchors.centerIn: parent
                        text: "教程"
                        color: cSub
                        font.pixelSize: compact ? 10 : 11
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: tutorialPopup.open()
                    }
                }

                Rectangle {
                    id: taskButton
                    width: compact ? 58 : 76
                    height: compact ? 28 : 30
                    radius: height / 2
                    color: cChip
                    border.color: cBorder
                    Text {
                        anchors.centerIn: parent
                        text: "任务 " + DownloadManager.activeCount
                        color: DownloadManager.activeCount > 0 ? cAccent : cSub
                        font.pixelSize: compact ? 10 : 11
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: taskPopup.open()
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
                    id: parseCard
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
                                    placeholderText: root.compact ? "粘贴链接 / BV 号"
                                                                  : "粘贴视频链接 / BV 号 / b23.tv 短链"
                                    placeholderTextColor: cSub
                                    selectByMouse: true
                                    onAccepted: root.doParse()
                                }
                            }

                            Rectangle {
                                id: parseButton
                                width: 96
                                height: 46
                                radius: 10
                                color: BiliClient.busy ? "#3a2a31" : (parseHover.hovered ? cAccentDeep : cAccent)
                                scale: parseArea.pressed ? 0.96 : 1

                                Behavior on scale {
                                    NumberAnimation { duration: 90 }
                                }

                                Text {
                                    anchors.centerIn: parent
                                    text: BiliClient.busy ? "解析中…" : "解析"
                                    color: "#ffffff"
                                    font.pixelSize: 14
                                    font.bold: true
                                }

                                HoverHandler { id: parseHover }

                                MouseArea {
                                    id: parseArea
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
                    id: infoCard
                    Layout.fillWidth: true
                    visible: root.info !== null
                    Layout.preferredHeight: visible ? infoCol.implicitHeight + 36 : 0
                    opacity: visible ? 1 : 0
                    color: cCard
                    radius: 14
                    border.color: cBorder
                    border.width: 1

                    Behavior on opacity {
                        NumberAnimation { duration: 200; easing.type: Easing.OutCubic }
                    }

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
                                        // 视频号没有分P与时长概念，改用互动数据展示
                                        if (root.info.platform === "sph") {
                                            var parts = ["作者：" + (root.info.author || "未知")];
                                            if (root.info.like)
                                                parts.push("赞 " + root.info.like);
                                            if (root.info.fav)
                                                parts.push("藏 " + root.info.fav);
                                            if (root.info.forward)
                                                parts.push("转 " + root.info.forward);
                                            if (root.info.comment)
                                                parts.push("评 " + root.info.comment);
                                            return parts.join("  ·  ");
                                        }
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
                                        color: cSelect
                                        Text {
                                            anchors.centerIn: parent
                                            text: (root.info && root.info.platform === "sph")
                                                  ? "视频号" : "BV 号"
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

                        // 画质（视频号只有单一清晰度，不显示选择器）
                        ColumnLayout {
                            Layout.fillWidth: true
                            visible: !(root.info && root.info.platform === "sph")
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
                                        readonly property bool locked: modelData.vip && !BiliClient.loggedIn
                                        width: chipLabel.implicitWidth + 26
                                        height: root.compact ? 36 : 32
                                        radius: 16
                                        opacity: locked ? 0.45 : 1.0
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
                                            onClicked: {
                                                if (locked)
                                                    root.toast("该画质需登录 B站账号后可选");
                                                else
                                                    AppSettings.quality = modelData.value;
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        // 下载类型（视频号只支持视频，不显示多选）
                        ColumnLayout {
                            Layout.fillWidth: true
                            visible: !(root.info && root.info.platform === "sph")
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
                                        { label: "视频", value: 1 },
                                        { label: "音频", value: 2 },
                                        { label: "字幕", value: 4 },
                                        { label: "合集打包", value: 8 }
                                    ]

                                    delegate: Rectangle {
                                        width: modeLabel.implicitWidth + 30
                                        height: root.compact ? 36 : 32
                                        radius: 16
                                        color: (AppSettings.mode & modelData.value) !== 0
                                               ? cSelect : cInput
                                        border.color: (AppSettings.mode & modelData.value) !== 0
                                                      ? cAccent : cBorder

                                        Text {
                                            id: modeLabel
                                            anchors.centerIn: parent
                                            text: modelData.label
                                            color: (AppSettings.mode & modelData.value) !== 0
                                                   ? cAccent : cText
                                            font.pixelSize: 12
                                        }

                                        MouseArea {
                                            anchors.fill: parent
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                var bit = modelData.value;
                                                var m = AppSettings.mode;
                                                if ((m & bit) !== 0) {
                                                    var next = m & ~bit;
                                                    if ((next & 7) === 0) {
                                                        root.toast("至少保留视频/音频/字幕中的一项");
                                                        return;
                                                    }
                                                    AppSettings.mode = next;
                                                } else {
                                                    AppSettings.mode = m | bit;
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        // 字幕语言（勾选字幕后显示，选项随视频变化）
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            visible: (AppSettings.mode & 4) !== 0

                            Text {
                                text: "字幕语言"
                                color: cSub
                                font.pixelSize: 12
                            }

                            Flow {
                                Layout.fillWidth: true
                                spacing: 8
                                visible: root.subtitleLangs.length > 0

                                Repeater {
                                    model: root.subtitleLangs

                                    delegate: Rectangle {
                                        width: langLabel.implicitWidth + 26
                                        height: root.compact ? 34 : 30
                                        radius: 15
                                        color: root.subtitleLang === modelData.lan ? cSelect : cInput
                                        border.color: root.subtitleLang === modelData.lan
                                                      ? cAccent : cBorder

                                        Text {
                                            id: langLabel
                                            anchors.centerIn: parent
                                            text: modelData.lanDoc || modelData.lan || "字幕"
                                            color: root.subtitleLang === modelData.lan
                                                   ? cAccent : cText
                                            font.pixelSize: 12
                                        }

                                        MouseArea {
                                            anchors.fill: parent
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                root.subtitleLang = modelData.lan;
                                                AppSettings.subtitleLang = modelData.lan;
                                            }
                                        }
                                    }
                                }
                            }

                            Text {
                                visible: root.subtitleLangs.length === 0
                                Layout.fillWidth: true
                                text: root.info ? "当前视频没有可用字幕，勾选字幕时会自动跳过"
                                                : "解析后会显示当前视频的可用字幕语言"
                                color: cSub
                                font.pixelSize: 11
                                wrapMode: Text.WordWrap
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
                                scale: downloadArea.pressed ? 0.96 : 1

                                Behavior on scale {
                                    NumberAnimation { duration: 90 }
                                }

                                Text {
                                    anchors.centerIn: parent
                                    text: (root.info && root.info.platform === "sph")
                                          ? "下载视频" : "开始下载"
                                    color: "#ffffff"
                                    font.pixelSize: 14
                                    font.bold: true
                                }

                                HoverHandler { id: downloadHover }

                                MouseArea {
                                    id: downloadArea
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        if (root.info && root.info.platform === "sph")
                                            root.startSphDownload();
                                        else
                                            root.startDownload();
                                    }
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

                            Rectangle {
                                width: 38
                                height: 24
                                radius: 12
                                color: root.pageGridView ? cInput : cSelect
                                border.color: root.pageGridView ? cBorder : cAccent
                                Text {
                                    anchors.centerIn: parent
                                    text: "列表"
                                    color: root.pageGridView ? cSub : cAccent
                                    font.pixelSize: 11
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.pageGridView = false
                                }
                            }

                            Rectangle {
                                width: 38
                                height: 24
                                radius: 12
                                color: root.pageGridView ? cSelect : cInput
                                border.color: root.pageGridView ? cAccent : cBorder
                                Text {
                                    anchors.centerIn: parent
                                    text: "宫格"
                                    color: root.pageGridView ? cAccent : cSub
                                    font.pixelSize: 11
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.pageGridView = true
                                }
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

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 34
                            visible: pageModel.count > 8
                            radius: 8
                            color: cInput
                            border.color: cBorder

                            TextField {
                                id: pageSearch
                                anchors.fill: parent
                                anchors.leftMargin: 12
                                anchors.rightMargin: 44
                                background: null
                                color: cText
                                font.pixelSize: 12
                                placeholderText: "搜索分P名称，回车定位"
                                placeholderTextColor: cSub
                                onAccepted: root.locatePage(text)
                            }

                            Text {
                                anchors.right: parent.right
                                anchors.rightMargin: 10
                                anchors.verticalCenter: parent.verticalCenter
                                text: pageSearch.text.length > 0 ? "定位" : ""
                                color: cAccent
                                font.pixelSize: 12
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.locatePage(pageSearch.text)
                                }
                            }
                        }

                        ListView {
                            id: pageList
                            Layout.fillWidth: true
                            visible: !root.pageGridView
                            Layout.preferredHeight: visible ? Math.min(pageModel.count * 50, 320) : 0
                            clip: true
                            model: pageModel
                            spacing: 6
                            cacheBuffer: 600
                            boundsBehavior: Flickable.StopAtBounds
                            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                            delegate: Rectangle {
                                width: pageList.width
                                height: 44
                                radius: 8
                                color: checked ? cSelect : cCardSoft
                                border.color: checked ? cSelectBorder : "transparent"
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
                                        border.color: checked ? cAccent : cCheckBorder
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
                                        visible: downloaded
                                        text: "已下载"
                                        color: cAccent
                                        font.pixelSize: 10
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
                                    property bool longPressed: false
                                    onPressed: longPressed = false
                                    onPressAndHold: {
                                        longPressed = true;
                                        root.showPreview(index);
                                    }
                                    onClicked: {
                                        if (longPressed)
                                            return;
                                        pageModel.setProperty(index, "checked", !checked);
                                        root.saveSession();
                                    }
                                }
                            }
                        }

                        // 宫格视图（缩略图 + 多选）
                        GridView {
                            id: pageGrid
                            Layout.fillWidth: true
                            visible: root.pageGridView
                            Layout.preferredHeight: visible
                                                   ? Math.min(Math.ceil(pageModel.count / 3) * 96 + 6, 320)
                                                   : 0
                            cellWidth: Math.floor(width / 3)
                            cellHeight: 96
                            clip: true
                            model: pageModel
                            cacheBuffer: 600
                            boundsBehavior: Flickable.StopAtBounds
                            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                            delegate: Rectangle {
                                width: pageGrid.cellWidth - 8
                                height: 86
                                radius: 8
                                color: checked ? cSelect : cCardSoft
                                border.color: checked ? cSelectBorder : "transparent"
                                border.width: 1
                                clip: true

                                Rectangle {
                                    id: thumbBox
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.top: parent.top
                                    anchors.margins: 3
                                    height: 50
                                    radius: 6
                                    color: cInput
                                    clip: true

                                    Image {
                                        anchors.fill: parent
                                        source: cover
                                        fillMode: Image.PreserveAspectCrop
                                        asynchronous: true
                                        cache: true
                                        sourceSize.width: 360
                                    }

                                    Rectangle {
                                        anchors.left: parent.left
                                        anchors.bottom: parent.bottom
                                        anchors.margins: 3
                                        width: durLabel.implicitWidth + 8
                                        height: 15
                                        radius: 4
                                        color: "#aa000000"
                                        Text {
                                            id: durLabel
                                            anchors.centerIn: parent
                                            text: root.formatDuration(duration)
                                            color: "#ffffff"
                                            font.pixelSize: 9
                                        }
                                    }

                                    Rectangle {
                                        visible: downloaded
                                        anchors.right: parent.right
                                        anchors.bottom: parent.bottom
                                        anchors.margins: 3
                                        width: dlBadge.implicitWidth + 8
                                        height: 15
                                        radius: 4
                                        color: "#cc2e7d5b"
                                        Text {
                                            id: dlBadge
                                            anchors.centerIn: parent
                                            text: "已下载"
                                            color: "#ffffff"
                                            font.pixelSize: 9
                                        }
                                    }

                                    Rectangle {
                                        anchors.right: parent.right
                                        anchors.top: parent.top
                                        anchors.margins: 3
                                        width: 16
                                        height: 16
                                        radius: 8
                                        visible: checked
                                        color: cAccent
                                        Text {
                                            anchors.centerIn: parent
                                            text: "✓"
                                            color: "#ffffff"
                                            font.pixelSize: 10
                                            font.bold: true
                                        }
                                    }
                                }

                                Text {
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.bottom: parent.bottom
                                    anchors.margins: 5
                                    text: "P" + (index + 1) + " " + part
                                    color: cText
                                    font.pixelSize: 10
                                    elide: Text.ElideRight
                                }

                                MouseArea {
                                    id: gridItemArea
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    preventStealing: selecting
                                    property real startX: 0
                                    property real startY: 0
                                    property bool selecting: false
                                    property bool moved: false
                                    property bool targetValue: true
                                    property int lastIndex: -1
                                    property bool longPressed: false

                                    function indexAtPoint(px, py) {
                                        // contentItem 才是滚动内容坐标系，indexAt 需要内容坐标
                                        var pt = mapToItem(pageGrid.contentItem, px, py);
                                        var idx = pageGrid.indexAt(pt.x, pt.y);
                                        if (idx < 0) {
                                            var col = Math.floor(pt.x / pageGrid.cellWidth);
                                            var row = Math.floor(pt.y / pageGrid.cellHeight);
                                            col = Math.max(0, Math.min(2, col));
                                            row = Math.max(0, row);
                                            idx = row * 3 + col;
                                        }
                                        return Math.max(0, Math.min(pageModel.count - 1, idx));
                                    }

                                    onPressed: {
                                        startX = mouse.x;
                                        startY = mouse.y;
                                        selecting = false;
                                        moved = false;
                                        longPressed = false;
                                        lastIndex = index;
                                    }
                                    onPressAndHold: {
                                        longPressed = true;
                                        root.showPreview(index);
                                    }
                                    onPositionChanged: {
                                        var dx = mouse.x - startX;
                                        var dy = mouse.y - startY;
                                        var adx = Math.abs(dx);
                                        var ady = Math.abs(dy);
                                        if (adx > 8 || ady > 8)
                                            moved = true;
                                        if (!selecting) {
                                            // 横向轻扫进入多选，之后只勾选手指划过的格子
                                            if (adx > 8 && adx >= ady * 0.7) {
                                                selecting = true;
                                                pageGrid.interactive = false;
                                                targetValue = !checked;
                                                pageModel.setProperty(index, "checked", targetValue);
                                                lastIndex = index;
                                            }
                                            return;
                                        }
                                        var idx = indexAtPoint(mouse.x, mouse.y);
                                        if (idx !== lastIndex) {
                                            var step = idx > lastIndex ? 1 : -1;
                                            for (var i = lastIndex + step; ; i += step) {
                                                pageModel.setProperty(i, "checked", targetValue);
                                                if (i === idx)
                                                    break;
                                            }
                                            lastIndex = idx;
                                        }
                                    }
                                    onReleased: {
                                        if (!moved && !longPressed)
                                            pageModel.setProperty(index, "checked", !checked);
                                        selecting = false;
                                        pageGrid.interactive = true;
                                        root.saveSession();
                                    }
                                    onCanceled: {
                                        selecting = false;
                                        pageGrid.interactive = true;
                                        moved = true;
                                    }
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
                    color: settingsHover.hovered ? cHover : "transparent"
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
                    color: openHover.hovered ? cHover : "transparent"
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
                        onClicked: {
                            AppSettings.openOutputDir();
                            if (Qt.platform.os === "android")
                                root.toast("文件位置：文件管理 → 下载 → B站视频");
                        }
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
        color: cToastBg
        border.color: cToastBorder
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
        enter: Transition {
            NumberAnimation {
                property: "opacity"; from: 0; to: 1; duration: 150; easing.type: Easing.OutCubic
            }
        }
        exit: Transition {
            NumberAnimation {
                property: "opacity"; to: 0
                duration: 110; easing.type: Easing.InCubic
            }
        }
        property int filter: 0 // 0 全部 1 下载中 2 已结束
        readonly property int filteredCount: filter === 0 ? DownloadManager.taskCount
                                            : filter === 1 ? (DownloadManager.activeCount + DownloadManager.pausedCount)
                                            : DownloadManager.endedCount
        width: Math.min(root.width - 32, 680)
        height: Math.min(root.height - 90, 620)
        anchors.centerIn: parent
        modal: true
        padding: 18
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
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
                    visible: DownloadManager.activeCount > 0
                    text: "暂停全部"
                    color: cSub
                    font.pixelSize: 12
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: DownloadManager.pauseAll()
                    }
                }

                Text {
                    visible: DownloadManager.pausedCount > 0
                    text: "继续全部"
                    color: cAccent
                    font.pixelSize: 12
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            DownloadManager.resumeAll();
                            root.toast("已继续 " + DownloadManager.pausedCount + " 个暂停任务");
                        }
                    }
                }

                Text {
                    visible: DownloadManager.failedCount > 0
                    text: "重试失败(" + DownloadManager.failedCount + ")"
                    color: cAccent
                    font.pixelSize: 12
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: DownloadManager.retryFailed()
                    }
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

                Rectangle {
                    width: 56
                    height: 28
                    radius: 14
                    color: cChip
                    Text {
                        anchors.centerIn: parent
                        text: "关闭"
                        color: cSub
                        font.pixelSize: 11
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: taskPopup.close()
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Repeater {
                    model: [
                        { label: "全部", value: 0 },
                        { label: "下载中", value: 1 },
                        { label: "已结束", value: 2 }
                    ]
                    delegate: Rectangle {
                        width: filterLabel.implicitWidth + 24
                        height: 28
                        radius: 14
                        color: taskPopup.filter === modelData.value ? cSelect : cInput
                        border.color: taskPopup.filter === modelData.value ? cAccent : cBorder
                        Text {
                            id: filterLabel
                            anchors.centerIn: parent
                            text: modelData.label
                            color: taskPopup.filter === modelData.value ? cAccent : cSub
                            font.pixelSize: 11
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: taskPopup.filter = modelData.value
                        }
                    }
                }

                Item { Layout.fillWidth: true }
            }

            Text {
                Layout.fillWidth: true
                visible: taskPopup.filteredCount === 0
                text: DownloadManager.taskCount === 0 ? "还没有下载任务" : "该分类暂无任务"
                color: cSub
                font.pixelSize: 12
                horizontalAlignment: Text.AlignHCenter
                topPadding: 40
            }

            ListView {
                id: taskList
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 0
                model: DownloadManager
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                section.property: "groupTitle"
                section.criteria: ViewSection.FullString
                section.delegate: Rectangle {
                    readonly property var stats: root.groupStatsMap[section] || ({ total: 0, done: 0, failed: 0 })
                    readonly property bool collapsed: root.groupCollapsed[section] === true
                    width: ListView.view.width
                    height: 34
                    color: "transparent"

                    Rectangle {
                        anchors.fill: parent
                        anchors.topMargin: 4
                        anchors.bottomMargin: 2
                        radius: 8
                        color: cInput
                        border.color: cBorder

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: 8

                            Text {
                                text: collapsed ? "+" : "-"
                                color: cAccent
                                font.pixelSize: 14
                                font.bold: true
                            }

                            Text {
                                Layout.fillWidth: true
                                text: section
                                color: cText
                                font.pixelSize: 11
                                font.bold: true
                                elide: Text.ElideRight
                            }

                            Text {
                                text: stats.done + "/" + stats.total
                                color: stats.done === stats.total ? "#69d08a" : cSub
                                font.pixelSize: 10
                            }

                            Text {
                                visible: stats.failed > 0
                                text: "失败 " + stats.failed
                                color: "#ff7b8a"
                                font.pixelSize: 10
                            }
                        }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.toggleGroup(section)
                        }
                    }
                }

                add: Transition {
                    ParallelAnimation {
                        NumberAnimation {
                            property: "opacity"; from: 0; to: 1
                            duration: 200; easing.type: Easing.OutCubic
                        }
                        NumberAnimation {
                            property: "x"; from: 18; to: 0
                            duration: 240; easing.type: Easing.OutCubic
                        }
                    }
                }
                remove: Transition {
                    ParallelAnimation {
                        NumberAnimation {
                            property: "opacity"; to: 0
                            duration: 150; easing.type: Easing.InCubic
                        }
                        NumberAnimation {
                            property: "x"; to: 26
                            duration: 170; easing.type: Easing.InCubic
                        }
                    }
                }
                displaced: Transition {
                    NumberAnimation {
                        property: "y"; duration: 180; easing.type: Easing.OutCubic
                    }
                }

                delegate: Item {
                    readonly property bool endedTask: taskState === 2 || taskState === 3 || taskState === 4
                    readonly property bool filtered: taskPopup.filter === 0
                                                     || (taskPopup.filter === 1 ? !endedTask : endedTask)
                    readonly property bool collapsed: root.groupCollapsed[groupTitle] === true
                    readonly property bool shown: filtered && !collapsed
                    width: ListView.view.width
                    height: shown ? 82 : 0
                    opacity: shown ? 1 : 0
                    visible: shown

                    Behavior on height { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }
                    Behavior on opacity { NumberAnimation { duration: 140 } }

                    Rectangle {
                        width: parent.width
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
                                color: taskState === 2 ? "#69d08a" : (taskState === 3 ? "#ff7b8a" : cSub)
                                font.pixelSize: 11
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 5
                            radius: 2.5
                            color: cTrack

                            Rectangle {
                                width: parent.width * Math.max(0, Math.min(1, progress))
                                height: parent.height
                                radius: parent.radius
                                color: taskState === 2 ? "#69d08a" : cAccent

                                Behavior on width {
                                    NumberAnimation { duration: 260; easing.type: Easing.OutCubic }
                                }
                                Behavior on color {
                                    ColorAnimation { duration: 200 }
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            Text {
                                Layout.fillWidth: true
                                text: (taskState === 3 ? error : step)
                                      + (speedText ? "  ·  " + speedText : "")
                                      + (etaText ? "  ·  " + etaText : "")
                                color: taskState === 3 ? "#ff7b8a" : cSub
                                font.pixelSize: 10
                                elide: Text.ElideRight
                            }

                            Row {
                                spacing: 12

                                Text {
                                    visible: taskState === 0 || taskState === 1
                                    text: "暂停"
                                    color: cSub
                                    font.pixelSize: 11
                                    leftPadding: 6
                                    rightPadding: 6
                                    topPadding: 5
                                    bottomPadding: 5
                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: DownloadManager.pause(index)
                                    }
                                }

                                Text {
                                    visible: taskState === 5
                                    text: "继续"
                                    color: cAccent
                                    font.pixelSize: 11
                                    leftPadding: 6
                                    rightPadding: 6
                                    topPadding: 5
                                    bottomPadding: 5
                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: DownloadManager.resume(index)
                                    }
                                }

                                Text {
                                    visible: taskState === 3 || taskState === 4
                                    text: "重试"
                                    color: cAccent
                                    font.pixelSize: 11
                                    leftPadding: 6
                                    rightPadding: 6
                                    topPadding: 5
                                    bottomPadding: 5
                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: DownloadManager.retry(index)
                                    }
                                }

                                Text {
                                    visible: taskState === 2 && outputPath !== ""
                                    text: "播放"
                                    color: cAccent
                                    font.pixelSize: 11
                                    leftPadding: 6
                                    rightPadding: 6
                                    topPadding: 5
                                    bottomPadding: 5
                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: DownloadManager.playTask(index)
                                    }
                                }

                                Text {
                                    text: "删除"
                                    color: cSub
                                    font.pixelSize: 11
                                    leftPadding: 6
                                    rightPadding: 6
                                    topPadding: 5
                                    bottomPadding: 5
                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: DownloadManager.removeTask(index)
                                    }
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
        enter: Transition {
            NumberAnimation {
                property: "opacity"; from: 0; to: 1; duration: 150; easing.type: Easing.OutCubic
            }
        }
        exit: Transition {
            NumberAnimation {
                property: "opacity"; to: 0
                duration: 110; easing.type: Easing.InCubic
            }
        }
        width: Math.min(root.width - 40, 440)
        height: loginCol.implicitHeight + 40
        anchors.centerIn: parent
        modal: true
        padding: 20
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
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
                Rectangle {
                    width: 56
                    height: 28
                    radius: 14
                    color: cChip
                    Text {
                        anchors.centerIn: parent
                        text: "关闭"
                        color: cSub
                        font.pixelSize: 11
                    }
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
                text: BiliClient.userName === "已登录" ? "已登录"
                                                        : "已登录：" + BiliClient.userName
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
                visible: !BiliClient.loggedIn && !root.isAndroid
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

            // 手机端：应用内打开 B站网页登录
            ColumnLayout {
                Layout.fillWidth: true
                visible: !BiliClient.loggedIn && root.isAndroid
                spacing: 10

                Text {
                    Layout.fillWidth: true
                    text: "使用 B站网页登录，登录完成后会自动返回应用"
                    color: cSub
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 40
                    radius: 10
                    color: webLoginHover.hovered ? cAccentDeep : cAccent

                    Text {
                        anchors.centerIn: parent
                        text: "打开 B站网页登录"
                        color: "#ffffff"
                        font.pixelSize: 13
                        font.bold: true
                    }

                    HoverHandler { id: webLoginHover }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: BiliClient.startWebLogin()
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

    // ================= 分P 预览（长按） =================
    Popup {
        id: previewPopup
        property int pageIndex: 0
        enter: Transition {
            NumberAnimation {
                property: "opacity"; from: 0; to: 1; duration: 130; easing.type: Easing.OutCubic
            }
        }
        exit: Transition {
            NumberAnimation {
                property: "opacity"; to: 0
                duration: 110; easing.type: Easing.InCubic
            }
        }
        width: Math.min(root.width - 48, 380)
        anchors.centerIn: parent
        modal: true
        padding: 16
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        background: Rectangle {
            color: cCard
            radius: 14
            border.color: cBorder
        }

        contentItem: ColumnLayout {
            spacing: 10

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 170
                radius: 10
                color: cInput
                clip: true

                Image {
                    anchors.fill: parent
                    source: previewPopup.pageIndex >= 0 && previewPopup.pageIndex < pageModel.count
                            ? pageModel.get(previewPopup.pageIndex).cover : ""
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                    sourceSize.width: 720
                }

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (previewPopup.pageIndex < pageModel.count)
                            root.openCoverViewer(pageModel.get(previewPopup.pageIndex).cover);
                    }
                }

                Rectangle {
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.margins: 6
                    visible: previewPopup.pageIndex < pageModel.count
                             && pageModel.get(previewPopup.pageIndex).downloaded
                    width: dlPreview.implicitWidth + 10
                    height: 18
                    radius: 5
                    color: "#cc2e7d5b"
                    Text {
                        id: dlPreview
                        anchors.centerIn: parent
                        text: "已下载"
                        color: "#ffffff"
                        font.pixelSize: 10
                    }
                }
            }

            Text {
                Layout.fillWidth: true
                text: "P" + (previewPopup.pageIndex + 1) + "  "
                      + (previewPopup.pageIndex < pageModel.count
                         ? pageModel.get(previewPopup.pageIndex).part : "")
                color: cText
                font.pixelSize: 15
                font.bold: true
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
            }

            Text {
                Layout.fillWidth: true
                visible: !!(root.info && root.info.title)
                text: root.info ? root.info.title : ""
                color: cSub
                font.pixelSize: 11
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
            }

            Text {
                Layout.fillWidth: true
                text: (root.info && root.info.owner ? "UP主：" + root.info.owner + "   ·   " : "时长 ")
                      + (previewPopup.pageIndex < pageModel.count
                         ? root.formatDuration(pageModel.get(previewPopup.pageIndex).duration) : "")
                color: cSub
                font.pixelSize: 11
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 40
                    radius: 10
                    color: cAccent
                    Text {
                        anchors.centerIn: parent
                        text: "下载此P"
                        color: "#ffffff"
                        font.pixelSize: 13
                        font.bold: true
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.downloadPage(previewPopup.pageIndex)
                    }
                }

                Rectangle {
                    Layout.preferredWidth: 88
                    Layout.preferredHeight: 40
                    radius: 10
                    color: cInput
                    border.color: cBorder
                    Text {
                        anchors.centerIn: parent
                        text: "关闭"
                        color: cText
                        font.pixelSize: 13
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: previewPopup.close()
                    }
                }
            }

            Text {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: "在浏览器查看原片"
                color: cSub
                font.pixelSize: 10
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.openPreview(previewPopup.pageIndex)
                }
            }
        }
    }

    // 封面大图（应用内查看）
    Popup {
        id: coverViewer
        width: root.width
        height: root.height
        x: 0
        y: 0
        padding: 0
        modal: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        background: Rectangle { color: "#f2000000" }

        contentItem: Item {
            Image {
                id: coverViewerImage
                anchors.fill: parent
                anchors.margins: 14
                fillMode: Image.PreserveAspectFit
                asynchronous: true
            }

            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 28
                text: "点击任意位置关闭"
                color: "#cfd6e2"
                font.pixelSize: 11
            }

            MouseArea {
                anchors.fill: parent
                onClicked: root.closeCoverViewer()
            }
        }
    }

    // ================= 视频号退出确认 =================
    Popup {
        id: sphLogoutConfirm
        width: Math.min(root.width - 80, 320)
        height: 150
        anchors.centerIn: Overlay.overlay
        padding: 0
        modal: true
        closePolicy: Popup.CloseOnEscape
        background: Rectangle {
            radius: 14
            color: cCard
            border.color: cBorder
        }

        contentItem: ColumnLayout {
            anchors.fill: parent
            anchors.margins: 18
            spacing: 12

            Text {
                Layout.fillWidth: true
                text: "退出视频号登录？"
                color: cText
                font.pixelSize: 14
                font.bold: true
            }

            Text {
                Layout.fillWidth: true
                text: "退出后视频号链接只能解析出标题与封面，无法下载视频。"
                color: cSub
                font.pixelSize: 11
                wrapMode: Text.Wrap
                lineHeight: 1.35
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 34
                    radius: 8
                    color: cChip
                    border.color: cBorder
                    Text {
                        anchors.centerIn: parent
                        text: "取消"
                        color: cSub
                        font.pixelSize: 12
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: sphLogoutConfirm.close()
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 34
                    radius: 8
                    color: cAccent
                    Text {
                        anchors.centerIn: parent
                        text: "退出"
                        color: "#ffffff"
                        font.pixelSize: 12
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            BiliClient.logoutSph();
                            sphLogoutConfirm.close();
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
        height: Math.min(settingsCol.implicitHeight + 40, root.height - 40)
        anchors.centerIn: parent
        modal: true
        padding: 20
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        onOpened: root.refreshBatteryState()
        background: Rectangle {
            color: cCard
            radius: 14
            border.color: cBorder
        }

        contentItem: ScrollView {
            clip: true
            contentWidth: availableWidth

            ColumnLayout {
                id: settingsCol
                width: parent.width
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
                Rectangle {
                    width: 56
                    height: 28
                    radius: 14
                    color: cChip
                    Text {
                        anchors.centerIn: parent
                        text: "关闭"
                        color: cSub
                        font.pixelSize: 11
                    }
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
                    readOnly: true
                    selectByMouse: true
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                Rectangle {
                    Layout.preferredWidth: 110
                    Layout.preferredHeight: 36
                    radius: 10
                    color: cAccent
                    Text {
                        anchors.centerIn: parent
                        text: Qt.platform.os === "android" ? "默认目录" : "选择目录"
                        color: "#ffffff"
                        font.pixelSize: 12
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (Qt.platform.os === "android")
                                root.toast("手机端固定保存到 下载/B站视频");
                            else
                                outputDirDialog.open();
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
                        onClicked: {
                            AppSettings.openOutputDir();
                            if (Qt.platform.os === "android")
                                root.toast("文件位置：文件管理 → 下载 → B站视频");
                        }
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
                text: "失败重试次数"
                color: cSub
                font.pixelSize: 12
            }

            Flow {
                Layout.fillWidth: true
                spacing: 8

                Repeater {
                    model: [0, 1, 2, 3]
                    delegate: Rectangle {
                        width: 52
                        height: 32
                        radius: 16
                        color: AppSettings.retryCount === modelData ? cAccent : cInput
                        border.color: AppSettings.retryCount === modelData ? cAccent : cBorder
                        Text {
                            anchors.centerIn: parent
                            text: "" + modelData
                            color: AppSettings.retryCount === modelData ? "#ffffff" : cText
                            font.pixelSize: 12
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: AppSettings.retryCount = modelData
                        }
                    }
                }
            }

            Text {
                Layout.fillWidth: true
                text: "主题"
                color: cSub
                font.pixelSize: 12
            }

            Flow {
                Layout.fillWidth: true
                spacing: 8

                Repeater {
                    model: [
                        { label: "跟随系统", value: 0 },
                        { label: "深色", value: 1 },
                        { label: "浅色", value: 2 }
                    ]
                    delegate: Rectangle {
                        width: themeLabel.implicitWidth + 26
                        height: 32
                        radius: 16
                        color: AppSettings.themeMode === modelData.value ? cAccent : cInput
                        border.color: AppSettings.themeMode === modelData.value ? cAccent : cBorder
                        Text {
                            id: themeLabel
                            anchors.centerIn: parent
                            text: modelData.label
                            color: AppSettings.themeMode === modelData.value ? "#ffffff" : cText
                            font.pixelSize: 12
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: AppSettings.themeMode = modelData.value
                        }
                    }
                }
            }

            Text {
                Layout.fillWidth: true
                visible: root.isAndroid
                text: "后台保活"
                color: cSub
                font.pixelSize: 12
            }

            Rectangle {
                Layout.fillWidth: true
                visible: root.isAndroid
                Layout.preferredHeight: batteryCol.implicitHeight + 24
                radius: 10
                color: cInput
                border.color: root.batteryOk ? "#3f9d6a" : cBorder

                ColumnLayout {
                    id: batteryCol
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 12
                    spacing: 7

                    Text {
                        Layout.fillWidth: true
                        text: root.batteryOk ? "已允许后台运行" : "未允许后台运行 · 切回应用可能被系统重启"
                        color: root.batteryOk ? "#3f9d6a" : cText
                        font.pixelSize: 12
                        font.bold: true
                        wrapMode: Text.Wrap
                    }

                    Text {
                        Layout.fillWidth: true
                        text: "在系统设置中允许本应用「后台高耗电 / 自启动」，可避免切到后台后被系统清理，下载也会更稳定。"
                        color: cSub
                        font.pixelSize: 10
                        lineHeight: 1.3
                        wrapMode: Text.Wrap
                    }

                    Rectangle {
                        Layout.preferredWidth: 110
                        Layout.preferredHeight: 32
                        radius: 16
                        color: cAccent
                        Text {
                            anchors.centerIn: parent
                            text: "去系统设置"
                            color: "#ffffff"
                            font.pixelSize: 12
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                AppSettings.openBatterySettings();
                                root.toast("请允许本应用后台运行（后台高耗电）");
                                batteryRefreshTimer.restart();
                            }
                        }
                    }
                }
            }

            Text {
                Layout.fillWidth: true
                visible: root.isAndroid
                text: "下载浮窗"
                color: cSub
                font.pixelSize: 12
            }

            Rectangle {
                Layout.fillWidth: true
                visible: root.isAndroid
                Layout.preferredHeight: floatWindowCol.implicitHeight + 24
                radius: 10
                color: cInput
                border.color: AppSettings.floatWindow ? cAccent : cBorder

                ColumnLayout {
                    id: floatWindowCol
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 12
                    spacing: 7

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10

                        Text {
                            Layout.fillWidth: true
                            text: "下载进度小窗"
                            color: cText
                            font.pixelSize: 12
                            font.bold: true
                        }

                        Rectangle {
                            width: 52
                            height: 28
                            radius: 14
                            color: AppSettings.floatWindow ? cAccent : cChip
                            border.color: AppSettings.floatWindow ? cAccent : cBorder
                            Text {
                                anchors.centerIn: parent
                                text: AppSettings.floatWindow ? "已开" : "关闭"
                                color: AppSettings.floatWindow ? "#ffffff" : cSub
                                font.pixelSize: 11
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (!AppSettings.floatWindow) {
                                        if (!AppSettings.canShowFloatWindow()) {
                                            AppSettings.requestFloatWindowPermission();
                                            root.toast("请允许「显示在其他应用上层」，返回后再打开开关");
                                            return;
                                        }
                                    }
                                    AppSettings.floatWindow = !AppSettings.floatWindow;
                                    root.toast(AppSettings.floatWindow
                                               ? "已开启下载浮窗，切到后台也能看进度"
                                               : "已关闭下载浮窗");
                                }
                            }
                        }
                    }

                    Text {
                        Layout.fillWidth: true
                        text: AppSettings.canShowFloatWindow()
                              ? "在屏幕上方浮动显示下载进度，可拖动、点一下回到应用。"
                              : "需要「显示在其他应用上层」权限，点开关会跳转系统设置申请。"
                        color: AppSettings.canShowFloatWindow() ? cSub : "#e9a23b"
                        font.pixelSize: 10
                        lineHeight: 1.3
                        wrapMode: Text.Wrap
                    }
                }
            }

            Text {
                Layout.fillWidth: true
                text: "视频号解析"
                color: cSub
                font.pixelSize: 12
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: sphCol.implicitHeight + 24
                radius: 10
                color: cInput
                border.color: BiliClient.sphLoggedIn ? cAccent : cBorder

                ColumnLayout {
                    id: sphCol
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 12
                    spacing: 7

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10

                        Text {
                            Layout.fillWidth: true
                            text: "微信视频号下载"
                            color: cText
                            font.pixelSize: 12
                            font.bold: true
                        }

                        Rectangle {
                            width: 68
                            height: 28
                            radius: 14
                            color: BiliClient.sphLoggedIn ? cAccent : cChip
                            border.color: BiliClient.sphLoggedIn ? cAccent : cBorder
                            Text {
                                anchors.centerIn: parent
                                text: BiliClient.sphLoggedIn
                                      ? (BiliClient.sphAccountName.length > 0 ? "已登录" : "已登录")
                                      : "去登录"
                                color: BiliClient.sphLoggedIn ? "#ffffff" : cSub
                                font.pixelSize: 11
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (BiliClient.sphLoggedIn) {
                                        sphLogoutConfirm.open();
                                    } else {
                                        BiliClient.startSphLogin();
                                    }
                                }
                            }
                        }
                    }

                    Text {
                        Layout.fillWidth: true
                        text: BiliClient.sphLoggedIn
                              ? ("已登录" + (BiliClient.sphAccountName.length > 0
                                            ? "：" + BiliClient.sphAccountName
                                            : "")
                                 + "，粘贴视频号链接即可解析并下载视频。")
                              : "视频号的视频地址需要登录腾讯元宝才能获取。点「去登录」，在打开的网页里扫码登录后返回即可。"
                        color: BiliClient.sphLoggedIn ? cSub : "#e9a23b"
                        font.pixelSize: 10
                        lineHeight: 1.3
                        wrapMode: Text.Wrap
                    }
                }
            }

            Timer {
                id: batteryRefreshTimer
                interval: 2000
                repeat: true
                running: root.isAndroid && settingsPopup.opened
                onTriggered: root.refreshBatteryState()
            }

            Timer {
                id: floatRefreshTimer
                interval: 1500
                repeat: true
                running: root.isAndroid && settingsPopup.opened
                onTriggered: {
                    // 从系统授权页返回后刷新开关可用性
                    if (AppSettings.floatWindow && !AppSettings.canShowFloatWindow())
                        AppSettings.floatWindow = false;
                }
            }

            Text {
                Layout.fillWidth: true
                text: "帮助与关于"
                color: cSub
                font.pixelSize: 12
            }

            Flow {
                Layout.fillWidth: true
                spacing: 8

                Repeater {
                    model: [
                        { label: "检查更新", action: "update" },
                        { label: "GitHub 项目", action: "github" },
                        { label: "Issue 反馈", action: "issue" },
                        { label: "邮箱反馈", action: "mail" }
                    ]
                    delegate: Rectangle {
                        width: helpLabel.implicitWidth + 26
                        height: 32
                        radius: 16
                        color: cInput
                        border.color: cBorder
                        Text {
                            id: helpLabel
                            anchors.centerIn: parent
                            text: modelData.label
                            color: cText
                            font.pixelSize: 12
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (modelData.action === "tutorial") {
                                    settingsPopup.close();
                                    tutorialPopup.open();
                                } else if (modelData.action === "update") {
                                    root.toast("正在检查更新…");
                                    BiliClient.checkUpdate();
                                } else if (modelData.action === "issue") {
                                    AppSettings.openUrl("https://github.com/Li-Zhengyu/BiliDownloader/issues/new");
                                } else if (modelData.action === "mail") {
                                    AppSettings.openUrl("mailto:1780788201@qq.com?subject=B站下载器反馈");
                                } else {
                                    AppSettings.openUrl("https://github.com/Li-Zhengyu/BiliDownloader");
                                }
                            }
                        }
                    }
                }
            }

            Text {
                Layout.fillWidth: true
                text: "问题反馈 · GitHub Issue：github.com/Li-Zhengyu/BiliDownloader/issues · 邮箱：1780788201@qq.com"
                color: cSub
                font.pixelSize: 10
                wrapMode: Text.Wrap
            }

            Text {
                Layout.fillWidth: true
                text: "开发者：Li-Zhengyu · 仅用于个人学习研究，请勿传播侵权内容"
                color: cSub
                font.pixelSize: 10
                wrapMode: Text.Wrap
            }

            Text {
                Layout.fillWidth: true
                text: "版本 " + AppSettings.appVersion + " · Qt 重构版"
                color: cSub
                font.pixelSize: 10
            }
            }
        }
    }

    // ================= 使用教程 =================
    Popup {
        id: tutorialPopup
        enter: Transition {
            NumberAnimation {
                property: "opacity"; from: 0; to: 1; duration: 150; easing.type: Easing.OutCubic
            }
        }
        exit: Transition {
            NumberAnimation {
                property: "opacity"; to: 0
                duration: 110; easing.type: Easing.InCubic
            }
        }
        width: Math.min(root.width - 40, 460)
        height: Math.min(tutorialCol.implicitHeight + 40, root.height - 40)
        anchors.centerIn: parent
        modal: true
        padding: 20
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        background: Rectangle {
            color: cCard
            radius: 14
            border.color: cBorder
        }

        contentItem: ScrollView {
            clip: true
            contentWidth: availableWidth

            ColumnLayout {
                id: tutorialCol
                width: parent.width
                spacing: 12

                RowLayout {
                    Layout.fillWidth: true
                    Text {
                        Layout.fillWidth: true
                        text: "使用教程"
                        color: cText
                        font.pixelSize: 16
                        font.bold: true
                    }
                    Rectangle {
                        width: 56
                        height: 28
                        radius: 14
                        color: cChip
                        Text {
                            anchors.centerIn: parent
                            text: "关闭"
                            color: cSub
                            font.pixelSize: 11
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: tutorialPopup.close()
                        }
                    }
                }

                Text {
                    Layout.fillWidth: true
                    color: cSub
                    font.pixelSize: 11
                    wrapMode: Text.Wrap
                    text: "下面几个动画演示了最容易被忽略、但很好用的隐藏技巧。"
                }

                // ① 长按预览
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 112
                    radius: 10
                    color: cCardSoft
                    border.color: cBorder

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 10
                        spacing: 4

                        Text {
                            text: "① 长按分P：应用内预览，确认后再下载"
                            color: cText
                            font.pixelSize: 12
                            font.bold: true
                        }

                        Item {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true

                            Row {
                                anchors.horizontalCenter: parent.horizontalCenter
                                anchors.bottom: parent.bottom
                                anchors.bottomMargin: 6
                                spacing: 6
                                Repeater {
                                    model: 3
                                    Rectangle {
                                        width: 56
                                        height: 34
                                        radius: 6
                                        color: cInput
                                        border.color: cBorder
                                        Text {
                                            anchors.centerIn: parent
                                            text: "P" + (index + 1)
                                            color: cSub
                                            font.pixelSize: 9
                                        }
                                    }
                                }
                            }

                            Rectangle {
                                id: touDemoFinger
                                width: 14
                                height: 14
                                radius: 7
                                color: cAccent
                                opacity: 0.9
                                x: parent.width / 2 - width / 2
                                y: parent.height - 16
                            }

                            Rectangle {
                                id: touDemoCard
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                anchors.margins: 2
                                height: 34
                                radius: 7
                                color: cCard
                                border.color: cAccent
                                opacity: 0

                                Row {
                                    anchors.centerIn: parent
                                    spacing: 8
                                    Rectangle {
                                        width: 36
                                        height: 22
                                        radius: 4
                                        color: cInput
                                        Text {
                                            anchors.centerIn: parent
                                            text: "封面"
                                            color: cSub
                                            font.pixelSize: 7
                                        }
                                    }
                                    Text {
                                        text: "P2 预览 · 下载此P"
                                        color: cText
                                        font.pixelSize: 9
                                    }
                                }
                            }

                            SequentialAnimation {
                                running: tutorialPopup.opened
                                loops: Animation.Infinite
                                PropertyAnimation {
                                    target: touDemoFinger
                                    property: "scale"
                                    to: 0.65
                                    duration: 220
                                }
                                PauseAnimation { duration: 500 }
                                NumberAnimation {
                                    target: touDemoCard
                                    property: "opacity"
                                    to: 1
                                    duration: 220
                                }
                                PauseAnimation { duration: 1100 }
                                NumberAnimation {
                                    target: touDemoCard
                                    property: "opacity"
                                    to: 0
                                    duration: 200
                                }
                                PauseAnimation { duration: 300 }
                                PropertyAction {
                                    target: touDemoFinger
                                    property: "scale"
                                    value: 1
                                }
                                PauseAnimation { duration: 200 }
                            }
                        }
                    }
                }

                // ② 宫格多选
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 124
                    radius: 10
                    color: cCardSoft
                    border.color: cBorder

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 10
                        spacing: 4

                        Text {
                            text: "② 宫格视图：横滑选中整行，继续下滑框选多行"
                            color: cText
                            font.pixelSize: 12
                            font.bold: true
                        }

                        Item {
                            id: touSelDemo
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true

                            property int count: 0

                            Grid {
                                anchors.centerIn: parent
                                columns: 3
                                spacing: 6
                                Repeater {
                                    model: 6
                                    Rectangle {
                                        width: 52
                                        height: 30
                                        radius: 5
                                        color: index < touSelDemo.count ? cSelect : cInput
                                        border.color: index < touSelDemo.count
                                                      ? cSelectBorder : cBorder
                                        Text {
                                            anchors.centerIn: parent
                                            text: "P" + (index + 1)
                                                  + (index < touSelDemo.count ? " ✓" : "")
                                            color: index < touSelDemo.count ? cAccent : cSub
                                            font.pixelSize: 8
                                        }
                                    }
                                }
                            }

                            SequentialAnimation {
                                running: tutorialPopup.opened
                                loops: Animation.Infinite
                                PauseAnimation { duration: 400 }
                                NumberAnimation {
                                    target: touSelDemo
                                    property: "count"
                                    from: 0
                                    to: 3
                                    duration: 700
                                }
                                PauseAnimation { duration: 300 }
                                NumberAnimation {
                                    target: touSelDemo
                                    property: "count"
                                    from: 3
                                    to: 6
                                    duration: 700
                                }
                                PauseAnimation { duration: 1200 }
                                PropertyAction {
                                    target: touSelDemo
                                    property: "count"
                                    value: 0
                                }
                                PauseAnimation { duration: 300 }
                            }
                        }
                    }
                }

                // ③ 粘贴 / 分享解析
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 112
                    radius: 10
                    color: cCardSoft
                    border.color: cBorder

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 10
                        spacing: 4

                        Text {
                            text: "③ 复制链接 / 从 B站分享到本应用，自动填入解析"
                            color: cText
                            font.pixelSize: 12
                            font.bold: true
                        }

                        Item {
                            id: touPasteDemo
                            Layout.fillWidth: true
                            Layout.fillHeight: true

                            property int typed: 0
                            property real done: 0
                            readonly property string sample: "【标题】 https://b23.tv/xxxx"

                            Rectangle {
                                anchors.fill: parent
                                radius: 6
                                color: cInput
                                border.color: cBorder

                                Text {
                                    anchors.left: parent.left
                                    anchors.right: parseMini.left
                                    anchors.verticalCenter: parent.verticalCenter
                                    anchors.leftMargin: 8
                                    anchors.rightMargin: 6
                                    text: touPasteDemo.sample.substring(0, touPasteDemo.typed)
                                    color: cText
                                    font.pixelSize: 9
                                    elide: Text.ElideRight
                                }
                            }

                            Rectangle {
                                id: parseMini
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                width: 34
                                height: 22
                                radius: 5
                                color: cAccent
                                Text {
                                    anchors.centerIn: parent
                                    text: "解析"
                                    color: "#ffffff"
                                    font.pixelSize: 8
                                }
                            }

                            Rectangle {
                                anchors.left: parent.left
                                anchors.bottom: parent.bottom
                                height: 18
                                width: touDoneLabel.implicitWidth + 12
                                radius: 9
                                color: "#cc2e7d5b"
                                opacity: touPasteDemo.done
                                Text {
                                    id: touDoneLabel
                                    anchors.centerIn: parent
                                    text: "解析成功 · 10 个分P"
                                    color: "#ffffff"
                                    font.pixelSize: 8
                                }
                            }

                            SequentialAnimation {
                                running: tutorialPopup.opened
                                loops: Animation.Infinite
                                NumberAnimation {
                                    target: touPasteDemo
                                    property: "typed"
                                    from: 0
                                    to: touPasteDemo.sample.length
                                    duration: 1500
                                }
                                PauseAnimation { duration: 300 }
                                NumberAnimation {
                                    target: touPasteDemo
                                    property: "done"
                                    to: 1
                                    duration: 250
                                }
                                PauseAnimation { duration: 1300 }
                                PropertyAction {
                                    target: touPasteDemo
                                    property: "typed"
                                    value: 0
                                }
                                PropertyAction {
                                    target: touPasteDemo
                                    property: "done"
                                    value: 0
                                }
                                PauseAnimation { duration: 300 }
                            }
                        }
                    }
                }

                Text {
                    Layout.fillWidth: true
                    color: cSub
                    font.pixelSize: 11
                    lineHeight: 1.4
                    wrapMode: Text.Wrap
                    text: "更多隐藏技巧\n"
                          + "· 分P很多时，在分P上方搜索框输入名称，回车直接定位\n"
                          + "· 预览中点封面可看大图；「下载此P」不用返回列表勾选\n"
                          + "· 下载中通知栏显示进度，完成后点「播放」直接观看\n"
                          + "· 设置 → 后台保活：允许高耗电，避免切回应用时被系统重启\n"
                          + "· 设置 → 下载浮窗：切到后台也能浮动查看进度，可拖动、点一下回应用\n"
                          + "· 进程被系统清理后重新打开，未下完的任务会恢复成「已暂停」，点「任务 → 继续全部」接着下\n"
                          + "· 支持带标题的分享文本，会自动识别其中的链接"
                }

                Text {
                    Layout.fillWidth: true
                    color: cSub
                    font.pixelSize: 11
                    lineHeight: 1.4
                    wrapMode: Text.Wrap
                    text: "基础流程：粘贴 → 解析 → 选画质和分P → 开始下载。未登录最高 480P/720P，登录后可下载 1080P 及以上；文件默认保存到「下载/B站视频」。\n也支持微信视频号：粘贴 weixin.qq.com/sph/xxx 链接即可，首次需在「设置 → 视频号解析」登录腾讯元宝换取视频地址。"
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 38
                    radius: 10
                    color: cInput
                    border.color: cBorder
                    Text {
                        anchors.centerIn: parent
                        text: "重新观看新手引导"
                        color: cText
                        font.pixelSize: 12
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            tutorialPopup.close();
                            root.startTour();
                        }
                    }
                }
            }
        }
    }

    // ================= 更新 =================
    Popup {
        id: updatePopup
        enter: Transition {
            NumberAnimation {
                property: "opacity"; from: 0; to: 1; duration: 150; easing.type: Easing.OutCubic
            }
        }
        exit: Transition {
            NumberAnimation {
                property: "opacity"; to: 0
                duration: 110; easing.type: Easing.InCubic
            }
        }
        width: Math.min(root.width - 40, 440)
        anchors.centerIn: parent
        modal: true
        padding: 20
        closePolicy: root.forceUpdate ? Popup.NoAutoClose : Popup.CloseOnEscape
        background: Rectangle {
            color: cCard
            radius: 14
            border.color: cBorder
        }

        contentItem: ColumnLayout {
            spacing: 12

            Text {
                Layout.fillWidth: true
                text: "发现新版本 " + root.latestVersion
                color: cText
                font.pixelSize: 16
                font.bold: true
            }

            Text {
                Layout.fillWidth: true
                visible: root.forceUpdate
                text: "当前版本已不可用，请更新后继续使用"
                color: "#ff7b8a"
                font.pixelSize: 12
            }

            Text {
                Layout.fillWidth: true
                text: root.latestNotes
                color: cSub
                font.pixelSize: 11
                wrapMode: Text.Wrap
                maximumLineCount: 8
                elide: Text.ElideRight
            }

            // 下载进度
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 6
                visible: root.updateState === 1 || root.updateState === 2
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 8
                    radius: 4
                    color: cTrack
                    Rectangle {
                        width: parent.width * Math.max(0, Math.min(100, root.updatePercent)) / 100
                        height: parent.height
                        radius: 4
                        color: cAccent
                        Behavior on width { NumberAnimation { duration: 120 } }
                    }
                }
                Text {
                    text: root.updateState === 1
                          ? "正在后台下载安装包 " + root.updatePercent + "%"
                          : "安装包已准备好，点「立即安装」即可"
                    color: cSub
                    font.pixelSize: 11
                }
            }

            Text {
                Layout.fillWidth: true
                visible: root.updateState === 2
                text: "点击「立即安装」完成更新，安装后数据不会丢失"
                color: cSub
                font.pixelSize: 11
                wrapMode: Text.Wrap
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 38
                    radius: 10
                    color: cAccent
                    Text {
                        anchors.centerIn: parent
                        text: !root.updateHasInstaller ? "打开发布页"
                              : root.updateState === 1 ? "取消下载"
                              : root.updateState === 2 ? "立即安装"
                              : root.updateState === 3 ? "重新下载"
                              : "立即下载"
                        color: "#ffffff"
                        font.pixelSize: 13
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (!root.updateHasInstaller) {
                                AppSettings.openUrl(root.latestUrl);
                                return;
                            }
                            if (root.updateState === 1) {
                                BiliClient.cancelUpdate();
                                root.updateState = 0;
                                root.updatePercent = 0;
                            } else if (root.updateState === 2) {
                                BiliClient.installUpdate();
                            } else {
                                root.updateState = 1;
                                root.updatePercent = 0;
                                BiliClient.downloadUpdate(root.latestUrl);
                            }
                        }
                    }
                }

                Rectangle {
                    Layout.preferredWidth: 88
                    Layout.preferredHeight: 38
                    radius: 10
                    visible: !root.forceUpdate
                    color: cInput
                    border.color: cBorder
                    Text {
                        anchors.centerIn: parent
                        text: "稍后"
                        color: cText
                        font.pixelSize: 13
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            // 只关弹窗：下载中的继续下，已下好的安装包留着下次直接用
                            BiliClient.dismissUpdate();
                            updatePopup.close();
                        }
                    }
                }
            }
        }
    }

    // ================= 首启引导 =================
    Popup {
        id: guidePopup
        enter: Transition {
            NumberAnimation {
                property: "opacity"; from: 0; to: 1; duration: 150; easing.type: Easing.OutCubic
            }
        }
        exit: Transition {
            NumberAnimation {
                property: "opacity"; to: 0
                duration: 110; easing.type: Easing.InCubic
            }
        }
        width: Math.min(root.width - 40, 440)
        anchors.centerIn: parent
        modal: true
        padding: 20
        closePolicy: Popup.NoAutoClose
        background: Rectangle {
            color: cCard
            radius: 16
            border.color: cBorder
        }

        contentItem: ColumnLayout {
            spacing: 14

            Text {
                Layout.fillWidth: true
                text: "欢迎使用 B 站下载器"
                color: cText
                font.pixelSize: 18
                font.bold: true
            }

            Text {
                Layout.fillWidth: true
                text: "• 粘贴链接、BV 号或带标题的分享文本即可解析\n"
                      + "• 可在下方多选分 P / 合集，一次加入下载队列\n"
                      + "• 任务支持暂停、继续、重试，完成后点「播放」直接观看\n"
                      + "• 登录后可下载 1080P / 4K 等高清画质\n"
                      + "• 文件默认保存到「下载/B站视频」，可用底部「打开目录」查看"
                      + (root.isAndroid ? "\n• 建议在「设置 → 后台保活」中允许后台高耗电，避免切回应用时被系统重启" : "")
                color: cSub
                font.pixelSize: 12
                lineHeight: 1.4
                wrapMode: Text.Wrap
            }

            Text {
                Layout.fillWidth: true
                text: "下载内容版权归原作者所有，请勿用于商业用途或传播。"
                color: cSub
                font.pixelSize: 10
                wrapMode: Text.Wrap
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 40
                radius: 10
                color: cAccent
                Text {
                    anchors.centerIn: parent
                    text: "开始使用"
                    color: "#ffffff"
                    font.pixelSize: 14
                }
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        AppSettings.guideDone = true;
                        guidePopup.close();
                        if (!AppSettings.tourDone)
                            Qt.callLater(root.startTour);
                    }
                }
            }
        }
    }

    // ================= 新手分步引导 =================
    Item {
        id: tourOverlay
        anchors.fill: parent
        z: 4000
        visible: root.tourStep >= 0

        Rectangle {
            anchors.fill: parent
            color: "#a6000000"
            MouseArea { anchors.fill: parent }
        }

        Rectangle {
            id: tourHole
            z: 1
            color: "transparent"
            border.color: cAccent
            border.width: 2
            radius: 12
        }

        Rectangle {
            id: tourCard
            z: 2
            width: Math.min(root.width - 48, 340)
            height: tourCol.implicitHeight + 28
            radius: 14
            color: cCard
            border.color: cBorder

            ColumnLayout {
                id: tourCol
                anchors.fill: parent
                anchors.margins: 14
                spacing: 8

                Text {
                    Layout.fillWidth: true
                    text: root.tourStep >= 0 && root.tourStep < root.tourSteps.length
                          ? root.tourSteps[root.tourStep].title : ""
                    color: cText
                    font.pixelSize: 14
                    font.bold: true
                }

                Text {
                    Layout.fillWidth: true
                    text: root.tourStep >= 0 && root.tourStep < root.tourSteps.length
                          ? root.tourSteps[root.tourStep].desc : ""
                    color: cSub
                    font.pixelSize: 11
                    wrapMode: Text.Wrap
                    lineHeight: 1.35
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    Text {
                        text: (root.tourStep + 1) + " / " + root.tourSteps.length
                        color: cSub
                        font.pixelSize: 10
                    }

                    Item { Layout.fillWidth: true }

                    Text {
                        text: "跳过"
                        color: cSub
                        font.pixelSize: 12
                        padding: 8
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.finishTour()
                        }
                    }

                    Rectangle {
                        width: 84
                        height: 34
                        radius: 17
                        color: cAccent
                        Text {
                            anchors.centerIn: parent
                            text: root.tourStep + 1 >= root.tourSteps.length ? "完成" : "下一步"
                            color: "#ffffff"
                            font.pixelSize: 12
                            font.bold: true
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.nextTourStep()
                        }
                    }
                }
            }
        }
    }

    Component.onCompleted: {
        // 未登录时不保留 VIP 画质，避免下载失败
        if (!BiliClient.loggedIn && AppSettings.quality >= 112)
            AppSettings.quality = 80;
        if (!AppSettings.guideDone)
            guidePopup.open();
        else if (!AppSettings.tourDone)
            Qt.callLater(root.startTour);
        // 冷启动分享：同步取一次，避免信号早于界面就绪丢失
        var shared = BiliClient.consumeShareText();
        if (shared)
            root.handleShared(shared);
        else if (!root.restoreSession())
            Qt.callLater(root.checkClipboard);
        BiliClient.startShareWatch();
        // 上次没下完的任务：恢复成「已暂停」，提示用户手动继续，避免开机即抢带宽
        if (DownloadManager.restoredCount > 0) {
            Qt.callLater(function () {
                root.toast("已恢复 " + DownloadManager.restoredCount + " 个未完成任务，点「任务」查看");
            });
        }
        // 静默检查更新：有更新才弹窗，失败不打扰
        Qt.callLater(function () { BiliClient.checkUpdateSilently(); });
        root.refreshGroupStats();
        root.refreshBatteryState();
        AppSettings.setAppVisible(root.active);
        if (root.isAndroid && !root.batteryOk && AppSettings.guideDone) {
            Qt.callLater(function () {
                root.toast("建议在「设置 → 后台保活」中允许后台高耗电，避免返回时被重启");
            });
        }
    }
}

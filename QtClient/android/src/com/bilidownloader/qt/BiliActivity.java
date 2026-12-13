package com.bilidownloader.qt;

import android.app.Activity;
import android.app.Dialog;
import android.content.ClipData;
import android.content.Context;
import android.content.Intent;
import android.graphics.Color;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.PowerManager;
import android.provider.Settings;
import android.view.View;
import android.view.Window;
import android.view.WindowManager;
import android.webkit.CookieManager;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.LinearLayout;
import android.widget.TextView;

import org.qtproject.qt.android.bindings.QtActivity;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileWriter;
import java.text.SimpleDateFormat;
import java.util.Date;

/**
 * 自定义 Activity：捕获其他 App 通过「分享」传入的文本/链接。
 * 文本同时写入外部目录文件，避免 Activity 重建 / 进程重启导致丢失。
 */
public class BiliActivity extends QtActivity {
    private static final String BASE_DIR = "/sdcard/Android/data/com.bilidownloader.qt/files";
    private static final String PREFS_FILE = BASE_DIR + "/share_pending.txt";

    private static volatile String pendingSharedText = null;
    private static volatile BiliActivity sInstance = null;
    /// 应用级 Context：后台（Activity 不存在）时也能用，供通知/悬浮窗取用
    private static volatile Context sAppContext = null;

    @Override
    public void onCreate(Bundle savedInstanceState) {
        sInstance = this;
        sAppContext = getApplicationContext();
        capture(getIntent());
        super.onCreate(savedInstanceState);
    }

    @Override
    public void onDestroy() {
        if (sInstance == this)
            sInstance = null;
        super.onDestroy();
    }

    /** 用系统安装器安装已下载的 APK，返回是否成功拉起 */
    public static boolean installApk(String path) {
        BiliActivity activity = sInstance;
        if (activity == null)
            return false;
        try {
            File file = new File(path);
            if (!file.exists())
                return false;
            Uri uri = androidx.core.content.FileProvider.getUriForFile(activity,
                    activity.getPackageName() + ".qtprovider", file);
            Intent intent = new Intent(Intent.ACTION_VIEW);
            intent.setDataAndType(uri, "application/vnd.android.package-archive");
            intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION
                    | Intent.FLAG_ACTIVITY_NEW_TASK);
            activity.startActivity(intent);
            log("installApk ok: " + path);
            return true;
        } catch (Exception e) {
            log("installApk failed: " + e);
            return false;
        }
    }

    /** 跳到系统「后台耗电/电池优化」设置，逐级回退以适配国产 ROM。 */
    public static void openBatterySettings() {
        final Activity activity = sInstance;
        if (activity == null)
            return;
        activity.runOnUiThread(new Runnable() {
            @Override
            public void run() {
                final String pkg = activity.getPackageName();
                // 1) 系统“忽略电池优化”授权对话框
                try {
                    Intent i = new Intent(Settings.ACTION_REQUEST_IGNORE_BATTERY_OPTIMIZATIONS,
                            Uri.parse("package:" + pkg));
                    activity.startActivity(i);
                    log("battery: request sent");
                    return;
                } catch (Throwable t) {
                    log("battery: request failed " + t);
                }
                // 2) 应用详情页（大多数 ROM 可在此找到耗电管理）
                try {
                    Intent i = new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS,
                            Uri.parse("package:" + pkg));
                    i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
                    activity.startActivity(i);
                    log("battery: details sent");
                    return;
                } catch (Throwable t) {
                    log("battery: details failed " + t);
                }
                // 3) 电池优化应用列表
                try {
                    activity.startActivity(new Intent(
                            Settings.ACTION_IGNORE_BATTERY_OPTIMIZATION_SETTINGS));
                    log("battery: list sent");
                } catch (Throwable t) {
                    log("battery: list failed " + t);
                }
            }
        });
    }

    /** 是否已允许忽略电池优化（即“允许后台高耗电”）。 */
    public static boolean isIgnoringBatteryOptimizations() {
        Activity activity = sInstance;
        if (activity == null)
            return false;
        try {
            PowerManager pm = (PowerManager) activity.getSystemService(Context.POWER_SERVICE);
            return pm != null && pm.isIgnoringBatteryOptimizations(activity.getPackageName());
        } catch (Throwable t) {
            return false;
        }
    }

    /**
     * Android 10 及以下写公共下载目录需要存储权限；
     * 未授权时弹系统授权框（Android 11+ 走 MediaStore，无需申请）。
     */
    public static void requestStoragePermission() {
        final Activity activity = sInstance;
        if (activity == null)
            return;
        final int sdk = android.os.Build.VERSION.SDK_INT;
        if (sdk < 23 || sdk >= 30)
            return;
        activity.runOnUiThread(new Runnable() {
            @Override
            public void run() {
                try {
                    if (activity.checkSelfPermission(
                            android.Manifest.permission.WRITE_EXTERNAL_STORAGE)
                            == android.content.pm.PackageManager.PERMISSION_GRANTED)
                        return;
                    activity.requestPermissions(new String[]{
                            android.Manifest.permission.WRITE_EXTERNAL_STORAGE,
                            android.Manifest.permission.READ_EXTERNAL_STORAGE}, 1001);
                } catch (Throwable ignored) {
                }
            }
        });
    }

    // ================= 网页登录（在应用内打开 B站登录页） =================
    private static volatile String pendingLoginCookie = null;
    private static volatile Dialog loginDialog = null;

    /** 打开内置 WebView 加载 B站网页登录页，登录成功后回传 Cookie。 */
    public static void startWebLogin() {
        final Activity activity = sInstance;
        if (activity == null)
            return;
        activity.runOnUiThread(new Runnable() {
            @Override
            public void run() {
                showLoginDialog(activity);
            }
        });
    }

    private static void showLoginDialog(final Activity activity) {
        if (loginDialog != null && loginDialog.isShowing())
            return;
        pendingLoginCookie = null;

        final Dialog dialog = new Dialog(activity,
                android.R.style.Theme_DeviceDefault_Light_NoActionBar);
        final WebView web = new WebView(activity);
        web.setBackgroundColor(Color.WHITE);

        final float density = activity.getResources().getDisplayMetrics().density;
        final int padH = (int) (16 * density);
        final int padV = (int) (10 * density);

        LinearLayout root = new LinearLayout(activity);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setBackgroundColor(Color.WHITE);

        LinearLayout header = new LinearLayout(activity);
        header.setOrientation(LinearLayout.HORIZONTAL);
        header.setPadding(padH, padV, padH, padV);

        TextView title = new TextView(activity);
        title.setText("B站登录");
        title.setTextSize(16);
        title.setTextColor(Color.rgb(27, 31, 39));
        header.addView(title, new LinearLayout.LayoutParams(
                0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f));

        TextView close = new TextView(activity);
        close.setText("关闭");
        close.setTextSize(14);
        close.setTextColor(Color.rgb(251, 114, 153));
        close.setPadding(padH, padV / 2, 0, padV / 2);
        close.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                dialog.dismiss();
            }
        });
        header.addView(close);

        root.addView(header, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));
        root.addView(web, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, 0, 1f));

        WebSettings settings = web.getSettings();
        settings.setJavaScriptEnabled(true);
        settings.setDomStorageEnabled(true);
        settings.setDatabaseEnabled(true);
        settings.setUseWideViewPort(true);
        settings.setLoadWithOverviewMode(true);
        settings.setSupportZoom(true);
        settings.setBuiltInZoomControls(true);
        settings.setDisplayZoomControls(false);
        // 使用常见 Chrome 移动端 UA，避免登录页把 WebView 当成不支持的浏览器
        settings.setUserAgentString(
                "Mozilla/5.0 (Linux; Android 10; K) AppleWebKit/537.36 "
                        + "(KHTML, like Gecko) Chrome/120.0.0.0 Mobile Safari/537.36");

        final CookieManager cm = CookieManager.getInstance();
        cm.setAcceptCookie(true);
        cm.setAcceptThirdPartyCookies(web, true);

        web.setWebViewClient(new WebViewClient() {
            @Override
            public void onPageFinished(WebView view, String url) {
                String cookie = cm.getCookie("https://www.bilibili.com");
                if (cookie == null || !cookie.contains("SESSDATA=")) {
                    String passport = cm.getCookie("https://passport.bilibili.com");
                    if (passport != null && passport.contains("SESSDATA="))
                        cookie = passport;
                }
                if (cookie != null && cookie.contains("SESSDATA=")) {
                    pendingLoginCookie = cookie;
                    try {
                        cm.flush();
                    } catch (Throwable ignored) {
                    }
                    dialog.dismiss();
                }
            }
        });

        dialog.setOnDismissListener(new android.content.DialogInterface.OnDismissListener() {
            @Override
            public void onDismiss(android.content.DialogInterface d) {
                // 没有拿到 Cookie 就关闭：通知 Qt 端停止等待
                if (pendingLoginCookie == null)
                    pendingLoginCookie = "__cancel__";
                loginDialog = null;
                try {
                    web.loadUrl("about:blank");
                    web.destroy();
                } catch (Throwable ignored) {
                }
            }
        });

        dialog.setContentView(root);
        dialog.setCancelable(true);
        dialog.show();

        Window window = dialog.getWindow();
        if (window != null) {
            window.setLayout(WindowManager.LayoutParams.MATCH_PARENT,
                    WindowManager.LayoutParams.MATCH_PARENT);
            window.setBackgroundDrawableResource(android.R.color.white);
        }
        loginDialog = dialog;

        web.loadUrl("https://passport.bilibili.com/login?gourl=https%3A%2F%2Fwww.bilibili.com");
    }

    /** 取走网页登录得到的 Cookie；空串表示暂无，"__cancel__" 表示用户关闭了登录页。 */
    public static String takeLoginCookie() {
        String cookie = pendingLoginCookie;
        pendingLoginCookie = null;
        return cookie == null ? "" : cookie;
    }

    /** 退出登录时清除 WebView 里的 B站 Cookie，避免下次自动登录旧账号。 */
    public static void clearLoginCookies() {
        try {
            CookieManager cm = CookieManager.getInstance();
            cm.removeAllCookies(null);
            cm.flush();
        } catch (Throwable ignored) {
        }
    }

    @Override
    public void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        setIntent(intent);
        capture(intent);
    }

    private boolean looksLikeVideo(String s) {
        if (s == null || s.isEmpty())
            return false;
        String lower = s.toLowerCase();
        return lower.contains("b23.tv") || lower.contains("bilibili.com")
                || lower.contains("bili2233.cn") || s.matches(".*BV[0-9A-Za-z]{10}.*")
                || lower.matches(".*\\bav\\d+.*");
    }

    /** 遍历所有 extras 找一个像视频链接的内容（兼容各种分享 App 的字段差异） */
    private String scanExtras(Intent intent) {
        Bundle extras = intent.getExtras();
        if (extras == null)
            return null;
        String fallback = null;
        for (String key : extras.keySet()) {
            Object value = extras.get(key);
            String text = null;
            if (value instanceof CharSequence)
                text = value.toString();
            else if (value instanceof android.net.Uri)
                text = value.toString();
            if (text == null || text.isEmpty())
                continue;
            if (looksLikeVideo(text))
                return text;
            if (fallback == null && text.length() < 300
                    && text.toLowerCase().contains("http"))
                fallback = text;
        }
        return fallback;
    }

    private void capture(Intent intent) {
        if (intent == null)
            return;
        String action = intent.getAction();
        log("capture action=" + action);
        if (!Intent.ACTION_SEND.equals(action) && !Intent.ACTION_VIEW.equals(action))
            return;

        String text = null;
        CharSequence cs = intent.getCharSequenceExtra(Intent.EXTRA_TEXT);
        if (cs != null && cs.length() > 0)
            text = cs.toString();

        if (text == null || text.isEmpty()) {
            ClipData clip = intent.getClipData();
            if (clip != null && clip.getItemCount() > 0) {
                ClipData.Item item = clip.getItemAt(0);
                if (item.getText() != null && item.getText().length() > 0)
                    text = item.getText().toString();
                else if (item.getUri() != null)
                    text = item.getUri().toString();
            }
        }
        if (text == null || text.isEmpty()) {
            CharSequence subject = intent.getCharSequenceExtra(Intent.EXTRA_SUBJECT);
            if (subject != null && subject.length() > 0)
                text = subject.toString();
        }
        if (text == null || text.isEmpty())
            text = scanExtras(intent);
        if (text == null || text.isEmpty()) {
            CharSequence title = intent.getCharSequenceExtra(Intent.EXTRA_TITLE);
            if (title != null)
                text = title.toString();
        }
        if ((text == null || text.isEmpty()) && intent.getData() != null)
            text = intent.getData().toString();

        if (text != null && !text.isEmpty()) {
            pendingSharedText = text;
            writePending(text);
            log("pending=" + text);
        }
    }

    private static void writePending(String text) {
        try {
            File dir = new File(BASE_DIR);
            if (!dir.exists())
                dir.mkdirs();
            FileWriter w = new FileWriter(PREFS_FILE, false);
            w.write(text);
            w.close();
        } catch (Throwable ignored) {
        }
    }

    /** 取出并清空待处理的分享文本（内存 → 文件兜底），没有则返回 null。 */
    public static String takeSharedText() {
        String staticText = pendingSharedText;
        pendingSharedText = null;

        // 文件始终读取并删除，避免同一内容被重复触发
        String fileText = null;
        try {
            File f = new File(PREFS_FILE);
            if (f.exists() && f.length() > 0) {
                byte[] buf = new byte[(int) Math.min(f.length(), 8192)];
                FileInputStream in = new FileInputStream(f);
                int n = in.read(buf);
                in.close();
                f.delete();
                if (n > 0)
                    fileText = new String(buf, 0, n, "UTF-8").trim();
            }
        } catch (Throwable ignored) {
        }

        String text = (staticText != null && !staticText.isEmpty()) ? staticText : fileText;
        if (text != null && !text.isEmpty())
            log("take -> " + text);
        return (text == null || text.isEmpty()) ? null : text;
    }

    /** 当前 Context（Qt 应用级），Activity 未就绪时也能用 */
    private static Context appContext() {
        Context ctx = sAppContext;
        if (ctx == null && sInstance != null)
            ctx = sInstance.getApplicationContext();
        return ctx;
    }

    /** 供 Service 等其他组件注入 Context，保证后台也有可用上下文 */
    static void setAppContext(Context context) {
        if (context != null)
            sAppContext = context.getApplicationContext();
    }

    /** 是否已获得「悬浮窗 / 显示在其他应用上层」权限 */
    public static boolean canDrawOverlays() {
        try {
            if (Build.VERSION.SDK_INT < 23)
                return true;
            return Settings.canDrawOverlays(appContext());
        } catch (Throwable t) {
            return false;
        }
    }

    /** 申请悬浮窗权限：跳系统授权页，返回后由 Qt 侧重新读取状态 */
    public static void requestOverlayPermission() {
        final Activity activity = sInstance;
        if (activity == null)
            return;
        activity.runOnUiThread(new Runnable() {
            @Override
            public void run() {
                try {
                    Intent i = new Intent(Settings.ACTION_MANAGE_OVERLAY_PERMISSION,
                            Uri.parse("package:" + activity.getPackageName()));
                    i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
                    activity.startActivity(i);
                } catch (Throwable t) {
                    log("overlay: request failed " + t);
                }
            }
        });
    }

    // ================= 视频号登录（在应用内登录腾讯元宝） =================
    // 视频号视频直链需要元宝登录态换取 generalToken，因此单独开一个登录入口。
    private static volatile String pendingSphCookie = null;
    /** WebView 当前实时 Cookie，供 Qt 侧轮询验证；不消费 */
    private static volatile String sphLiveCookie = null;
    private static volatile Dialog sphDialog = null;

    /** 打开内置 WebView 加载腾讯元宝，登录成功后回传 Cookie。 */
    public static void startSphLogin() {
        final Activity activity = sInstance;
        if (activity == null)
            return;
        activity.runOnUiThread(new Runnable() {
            @Override
            public void run() {
                showSphLoginDialog(activity);
            }
        });
    }

    private static void showSphLoginDialog(final Activity activity) {
        if (sphDialog != null && sphDialog.isShowing())
            return;
        pendingSphCookie = null;
        sphLiveCookie = null;

        final Dialog dialog = new Dialog(activity,
                android.R.style.Theme_DeviceDefault_Light_NoActionBar);
        final WebView web = new WebView(activity);
        web.setBackgroundColor(Color.WHITE);

        final float density = activity.getResources().getDisplayMetrics().density;
        final int padH = (int) (16 * density);
        final int padV = (int) (10 * density);

        LinearLayout root = new LinearLayout(activity);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setBackgroundColor(Color.WHITE);

        LinearLayout header = new LinearLayout(activity);
        header.setOrientation(LinearLayout.HORIZONTAL);
        header.setPadding(padH, padV, padH, padV);

        TextView title = new TextView(activity);
        title.setText("视频号登录（腾讯元宝）");
        title.setTextSize(16);
        title.setTextColor(Color.rgb(27, 31, 39));
        header.addView(title, new LinearLayout.LayoutParams(
                0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f));

        TextView close = new TextView(activity);
        close.setText("关闭");
        close.setTextSize(14);
        close.setTextColor(Color.rgb(251, 114, 153));
        close.setPadding(padH, padV / 2, 0, padV / 2);
        close.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                dialog.dismiss();
            }
        });
        header.addView(close);

        root.addView(header, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));
        root.addView(web, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, 0, 1f));

        WebSettings settings = web.getSettings();
        settings.setJavaScriptEnabled(true);
        settings.setDomStorageEnabled(true);
        settings.setDatabaseEnabled(true);
        settings.setUseWideViewPort(true);
        settings.setLoadWithOverviewMode(true);
        settings.setSupportZoom(true);
        settings.setBuiltInZoomControls(true);
        settings.setDisplayZoomControls(false);
        settings.setUserAgentString(
                "Mozilla/5.0 (Linux; Android 10; K) AppleWebKit/537.36 "
                        + "(KHTML, like Gecko) Chrome/120.0.0.0 Mobile Safari/537.36");

        final CookieManager cm = CookieManager.getInstance();
        cm.setAcceptCookie(true);
        cm.setAcceptThirdPartyCookies(web, true);

        // 登录页不自动关闭。元宝对匿名访客也会下发 Cookie（含 hy_token 同名字段），
        // Java 侧无法可靠判断是否真的登录成功，因此这里只负责把 Cookie 暴露出去，
        // 由 Qt 侧调 /api/getuserinfo 验证；验证通过后 Qt 再调 closeSphLogin() 关闭。
        web.setWebViewClient(new WebViewClient() {
            @Override
            public void onPageFinished(WebView view, String url) {
                String cookie = cm.getCookie("https://yuanbao.tencent.com");
                if (cookie == null || cookie.isEmpty())
                    cookie = cm.getCookie("https://tencent.com");
                sphLiveCookie = cookie;
                try {
                    cm.flush();
                } catch (Throwable ignored) {
                }
                log("sph page finished, cookie keys=" + cookieKeys(cookie) + " url=" + url);
            }
        });

        dialog.setOnDismissListener(new android.content.DialogInterface.OnDismissListener() {
            @Override
            public void onDismiss(android.content.DialogInterface d) {
                if (pendingSphCookie == null)
                    pendingSphCookie = "__cancel__";
                sphDialog = null;
                try {
                    web.loadUrl("about:blank");
                    web.destroy();
                } catch (Throwable ignored) {
                }
            }
        });

        dialog.setContentView(root);
        dialog.setCancelable(true);
        dialog.show();

        Window window = dialog.getWindow();
        if (window != null) {
            window.setLayout(WindowManager.LayoutParams.MATCH_PARENT,
                    WindowManager.LayoutParams.MATCH_PARENT);
            window.setBackgroundDrawableResource(android.R.color.white);
        }
        sphDialog = dialog;

        web.loadUrl("https://yuanbao.tencent.com/");
    }

    /** 读取 WebView 当前元宝 Cookie（不消费、不关弹窗）。 */
    public static String peekSphLoginCookie() {
        String cookie = sphLiveCookie;
        if (cookie == null || cookie.isEmpty()) {
            try {
                CookieManager cm = CookieManager.getInstance();
                cookie = cm.getCookie("https://yuanbao.tencent.com");
                if (cookie == null || cookie.isEmpty())
                    cookie = cm.getCookie("https://tencent.com");
            } catch (Throwable ignored) {
            }
        }
        return cookie == null ? "" : cookie;
    }

    /** 关闭视频号登录弹窗（Qt 侧验证成功后调用）。 */
    public static void closeSphLogin() {
        final Dialog d = sphDialog;
        if (d != null) {
            d.dismiss();
        }
    }

    /** 登录页是否还开着。 */
    public static boolean sphLoginShowing() {
        Dialog d = sphDialog;
        return d != null && d.isShowing();
    }

    /** 只取 Cookie 字段名，避免把登录凭据写进日志。 */
    private static String cookieKeys(String cookie) {
        if (cookie == null || cookie.isEmpty())
            return "";
        StringBuilder names = new StringBuilder();
        for (String kv : cookie.split(";")) {
            int eq = kv.indexOf('=');
            if (eq > 0) {
                if (names.length() > 0)
                    names.append(',');
                names.append(kv.substring(0, eq).trim());
            }
        }
        return names.toString();
    }

    /** 取走元宝登录得到的 Cookie；空串表示暂无，"__cancel__" 表示用户关闭了登录页。 */
    public static String takeSphLoginCookie() {
        String cookie = pendingSphCookie;
        pendingSphCookie = null;
        return cookie == null ? "" : cookie;
    }

    /** 开关下载悬浮进度窗 */
    public static void setFloatWindowEnabled(boolean enabled) {
        try {
            BiliFloatWindow.get(appContext()).setEnabled(enabled);
            if (!enabled)
                BiliFloatWindow.get(appContext()).update(false, 0, 0, 0);
            log("float enabled=" + enabled);
        } catch (Throwable t) {
            log("float toggle failed " + t);
        }
    }

    /** 推送下载进度到悬浮窗 */
    public static void updateFloatWindow(boolean downloading, int percent,
                                        int activeCount, int taskCount) {
        try {
            BiliFloatWindow.get(appContext()).update(downloading, percent, activeCount, taskCount);
        } catch (Throwable ignored) {
        }
    }

    static void logFloat(String message) {
        log("float: " + message);
    }

    /** 供 Qt 侧写入视频号登录相关调试信息。 */
    public static void logSph(String message) {
        log("sph: " + message);
    }

    private static void log(String message) {
        try {
            File dir = new File(BASE_DIR);
            if (!dir.exists())
                dir.mkdirs();
            File f = new File(dir, "share_debug.log");
            if (f.length() > 64 * 1024)
                f.delete();
            SimpleDateFormat fmt = new SimpleDateFormat("MM-dd HH:mm:ss");
            FileWriter w = new FileWriter(f, true);
            w.write(fmt.format(new Date()) + " " + message + "\n");
            w.close();
        } catch (Throwable ignored) {
        }
    }
}

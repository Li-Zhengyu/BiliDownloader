package com.bilidownloader.qt;

import android.content.Context;
import android.graphics.Color;
import android.graphics.PixelFormat;
import android.graphics.drawable.GradientDrawable;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowManager;
import android.widget.LinearLayout;
import android.widget.TextView;

/**
 * 可拖动的下载进度小窗（系统悬浮窗）。
 * 只在用户于设置中开启后才显示；无悬浮窗权限时静默失败，不影响主流程。
 * 内容：标题行「下载中 N 个」+ 总进度条 + 百分比。
 */
public class BiliFloatWindow {
    private static final String TAG = "BiliFloat";

    private static BiliFloatWindow sInstance;

    private final Context mContext;
    private final WindowManager mWm;
    private final Handler mHandler = new Handler(Looper.getMainLooper());

    private LinearLayout mRoot;
    private View mBarFill;
    private TextView mTitle;
    private TextView mPercent;
    private WindowManager.LayoutParams mParams;
    private boolean mAdded = false;
    private boolean mEnabled = false;
    private int mLastPercent = -1;
    private String mLastTitle = "";

    private final Runnable mRefresh = new Runnable() {
        @Override
        public void run() {
            // 保留占位：外部通过 update() 推送数据
        }
    };

    private BiliFloatWindow(Context context) {
        mContext = context.getApplicationContext();
        mWm = (WindowManager) mContext.getSystemService(Context.WINDOW_SERVICE);
    }

    public static synchronized BiliFloatWindow get(Context context) {
        if (sInstance == null && context != null)
            sInstance = new BiliFloatWindow(context);
        return sInstance;
    }

    /** 用户开关：开启才允许显示。 */
    public void setEnabled(boolean enabled) {
        mEnabled = enabled;
        if (!enabled)
            hide();
    }

    /** 供 Qt 侧推送：downloading 为 true 时显示，false 且无任务时隐藏。 */
    public void update(boolean downloading, int percent, int activeCount, int taskCount) {
        if (!mEnabled) {
            hide();
            return;
        }
        if (!downloading || activeCount <= 0) {
            hide();
            return;
        }
        final String title = activeCount > 1 ? "正在下载 " + activeCount + " 个任务" : "正在下载";
        show(title, percent);
    }

    private void show(String title, int percent) {
        if (!mAdded) {
            if (!addView())
                return;
        }
        if (!title.equals(mLastTitle)) {
            mLastTitle = title;
            if (mTitle != null)
                mTitle.setText(title);
        }
        if (percent != mLastPercent) {
            mLastPercent = percent;
            if (mPercent != null)
                mPercent.setText(percent + "%");
            if (mBarFill != null && mBarFill.getLayoutParams() != null) {
                final int full = dp(112);
                mBarFill.getLayoutParams().width = Math.max(dp(2), full * Math.max(0, Math.min(100, percent)) / 100);
                mBarFill.requestLayout();
            }
        }
    }

    private void hide() {
        if (!mAdded || mRoot == null)
            return;
        try {
            mWm.removeViewImmediate(mRoot);
        } catch (Throwable ignored) {
        }
        mAdded = false;
        mLastPercent = -1;
        mLastTitle = "";
    }

    private boolean addView() {
        if (mWm == null)
            return false;
        if (Build.VERSION.SDK_INT >= 23 && !android.provider.Settings.canDrawOverlays(mContext)) {
            BiliActivity.logFloat("no overlay permission");
            return false;
        }

        GradientDrawable bg = new GradientDrawable();
        bg.setColor(0xF21A1F2B);
        bg.setCornerRadius(dp(18));
        bg.setStroke(dp(1), 0x40FB7299);

        LinearLayout root = new LinearLayout(mContext);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setBackground(bg);
        root.setPadding(dp(14), dp(10), dp(14), dp(11));

        LinearLayout row = new LinearLayout(mContext);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);

        TextView title = new TextView(mContext);
        title.setTextColor(Color.WHITE);
        title.setTextSize(12f);
        title.setText("正在下载");
        LinearLayout.LayoutParams tp = new LinearLayout.LayoutParams(0,
                LinearLayout.LayoutParams.WRAP_CONTENT, 1f);
        row.addView(title, tp);

        TextView percentText = new TextView(mContext);
        percentText.setTextColor(0xFFFB7299);
        percentText.setTextSize(12f);
        percentText.setText("0%");
        row.addView(percentText);

        root.addView(row);

        // 进度条底
        GradientDrawable trackBg = new GradientDrawable();
        trackBg.setColor(0xFF2A3141);
        trackBg.setCornerRadius(dp(3));
        LinearLayout track = new LinearLayout(mContext);
        track.setBackground(trackBg);
        LinearLayout.LayoutParams lpTrack = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, dp(5));
        lpTrack.topMargin = dp(8);
        root.addView(track, lpTrack);

        GradientDrawable fillBg = new GradientDrawable();
        fillBg.setColor(0xFFFB7299);
        fillBg.setCornerRadius(dp(3));
        View fill = new View(mContext);
        fill.setBackground(fillBg);
        LinearLayout.LayoutParams lpFill = new LinearLayout.LayoutParams(dp(2), dp(5));
        track.addView(fill, lpFill);

        int type;
        if (Build.VERSION.SDK_INT >= 26)
            type = WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY;
        else
            type = WindowManager.LayoutParams.TYPE_PHONE;

        mParams = new WindowManager.LayoutParams(
                WindowManager.LayoutParams.WRAP_CONTENT,
                WindowManager.LayoutParams.WRAP_CONTENT,
                type,
                WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE
                        | WindowManager.LayoutParams.FLAG_NOT_TOUCH_MODAL,
                PixelFormat.TRANSLUCENT);
        mParams.gravity = Gravity.TOP | Gravity.START;
        mParams.x = dp(16);
        mParams.y = dp(120);

        // 拖动：整体跟随手指，松手吸附到左右边缘
        root.setOnTouchListener(new View.OnTouchListener() {
            private int startX, startY;
            private float downX, downY;
            private boolean moved;

            @Override
            public boolean onTouch(View v, MotionEvent event) {
                switch (event.getAction()) {
                case MotionEvent.ACTION_DOWN:
                    startX = mParams.x;
                    startY = mParams.y;
                    downX = event.getRawX();
                    downY = event.getRawY();
                    moved = false;
                    return true;
                case MotionEvent.ACTION_MOVE:
                    int dx = (int) (event.getRawX() - downX);
                    int dy = (int) (event.getRawY() - downY);
                    if (Math.abs(dx) > dp(4) || Math.abs(dy) > dp(4))
                        moved = true;
                    mParams.x = startX + dx;
                    mParams.y = startY + dy;
                    try {
                        mWm.updateViewLayout(mRoot, mParams);
                    } catch (Throwable ignored) {
                    }
                    return true;
                case MotionEvent.ACTION_UP:
                    if (!moved) {
                        // 点击回应用
                        try {
                            android.content.Intent intent = mContext.getPackageManager()
                                    .getLaunchIntentForPackage(mContext.getPackageName());
                            if (intent != null) {
                                intent.addFlags(android.content.Intent.FLAG_ACTIVITY_NEW_TASK);
                                mContext.startActivity(intent);
                            }
                        } catch (Throwable ignored) {
                        }
                    } else {
                        // 吸附到最近的左右边缘
                        int screenW = mContext.getResources().getDisplayMetrics().widthPixels;
                        mParams.x = (mParams.x + mRoot.getWidth() / 2) > screenW / 2
                                ? screenW - mRoot.getWidth() - dp(12) : dp(12);
                        try {
                            mWm.updateViewLayout(mRoot, mParams);
                        } catch (Throwable ignored) {
                        }
                    }
                    return true;
                }
                return false;
            }
        });

        try {
            mWm.addView(root, mParams);
        } catch (Throwable t) {
            BiliActivity.logFloat("addView failed: " + t);
            return false;
        }

        mRoot = root;
        mTitle = title;
        mPercent = percentText;
        mBarFill = fill;
        mAdded = true;
        return true;
    }

    private int dp(int value) {
        return Math.round(mContext.getResources().getDisplayMetrics().density * value);
    }
}

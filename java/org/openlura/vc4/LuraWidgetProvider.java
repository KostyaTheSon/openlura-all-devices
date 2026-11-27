package org.openlura.vc4;

import android.app.PendingIntent;
import android.appwidget.AppWidgetManager;
import android.appwidget.AppWidgetProvider;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.graphics.Bitmap;
import android.util.Log;
import android.widget.RemoteViews;

public class LuraWidgetProvider extends AppWidgetProvider {
    public static final String ACTION_NEXT_EMO = "org.openlura.vc4.ACTION_NEXT_EMO";
    private static int sEmoIdx = 0;

    static {
        try {
            System.loadLibrary("openlura_vc4");
            Log.i("OpenLuraWidget", "libopenlura_vc4 loaded OK");
        } catch (Throwable t) {
            Log.e("OpenLuraWidget", "loadLibrary failed", t);
        }
    }

    public static native void nativeRenderWidget(Bitmap bmp, int emoIdx);

    @Override
    public void onUpdate(Context ctx, AppWidgetManager mgr, int[] ids) {
        Log.i("OpenLuraWidget", "onUpdate called, count=" + (ids == null ? 0 : ids.length));
        updateAll(ctx, mgr, ids);
    }

    @Override
    public void onReceive(Context ctx, Intent intent) {
        Log.i("OpenLuraWidget", "onReceive action=" + (intent != null ? intent.getAction() : "null"));
        super.onReceive(ctx, intent);
        if (intent != null && ACTION_NEXT_EMO.equals(intent.getAction())) {
            sEmoIdx = (sEmoIdx + 1) % 52;
            AppWidgetManager mgr = AppWidgetManager.getInstance(ctx);
            int[] ids = mgr.getAppWidgetIds(new ComponentName(ctx, LuraWidgetProvider.class));
            updateAll(ctx, mgr, ids);
        }
    }

    private static void updateAll(Context ctx, AppWidgetManager mgr, int[] ids) {
        if (ids == null || ids.length == 0) return;
        try {
            Bitmap bmp = Bitmap.createBitmap(80, 80, Bitmap.Config.ARGB_8888);
            nativeRenderWidget(bmp, sEmoIdx);

            Intent tapIntent = new Intent(ctx, LuraWidgetProvider.class);
            tapIntent.setAction(ACTION_NEXT_EMO);
            PendingIntent tapPi = PendingIntent.getBroadcast(
                ctx, 0, tapIntent, PendingIntent.FLAG_UPDATE_CURRENT
            );

            Intent openIntent = new Intent(ctx, android.app.NativeActivity.class);
            openIntent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            PendingIntent openPi = PendingIntent.getActivity(
                ctx, 1, openIntent, PendingIntent.FLAG_UPDATE_CURRENT
            );

            for (int id : ids) {
                RemoteViews rv = new RemoteViews(ctx.getPackageName(), R.layout.widget_lura);
                rv.setImageViewBitmap(R.id.widget_face, bmp);
                rv.setOnClickPendingIntent(R.id.widget_face, tapPi);
                rv.setOnClickPendingIntent(R.id.widget_open, openPi);
                mgr.updateAppWidget(id, rv);
            }
            Log.i("OpenLuraWidget", "updateAppWidget pushed OK!");
        } catch (Throwable t) {
            Log.e("OpenLuraWidget", "updateAll error", t);
        }
    }
}

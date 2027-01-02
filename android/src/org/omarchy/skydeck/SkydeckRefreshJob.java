package org.omarchy.skydeck;

import android.app.job.JobInfo;
import android.app.job.JobParameters;
import android.app.job.JobScheduler;
import android.app.job.JobService;
import android.appwidget.AppWidgetManager;
import android.content.ComponentName;
import android.content.Context;
import android.content.SharedPreferences;
import android.os.Handler;
import android.os.Looper;
import android.os.PersistableBundle;
import android.util.Log;

import org.qtproject.qt.android.QtNative;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.concurrent.Callable;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicBoolean;

/** Inexact, network-constrained weather updates even when the Qt activity is gone. */
public class SkydeckRefreshJob extends JobService {
    private static final String TAG = "SkydeckRefreshJob";
    private static final String PREFS = "widget_refresh_paths";
    private static final int PERIODIC = 7610, IMMEDIATE = 7611;
    private static final long INTERVAL = 15 * 60 * 1000L;
    private static final String CONFIG = "config", PREFERENCES = "preferences";
    private final Map<Integer, DownloadBatch> active = new HashMap<>();
    private final Handler main = new Handler(Looper.getMainLooper());
    private static boolean nativeLoaded;

    /** Called by the app so the job uses exactly the same Qt-resolved paths. */
    public static void configure(Context context, String config, String preferences) {
        if (config == null || config.isEmpty() || preferences == null || preferences.isEmpty()) return;
        SharedPreferences stored = context.getSharedPreferences(PREFS, MODE_PRIVATE);
        stored.edit().putString(CONFIG, config).putString(PREFERENCES, preferences).apply();
        schedule(context);
    }

    static void schedule(Context context) {
        if (!hasWidgets(context)) { cancel(context); return; }
        SharedPreferences stored = context.getSharedPreferences(PREFS, MODE_PRIVATE);
        String config = stored.getString(CONFIG, ""), preferences = stored.getString(PREFERENCES, "");
        // Existing users may have a Qt-specific settings directory. The first
        // launch after upgrade records it; don't guess and overwrite their towns.
        if (config.isEmpty() || preferences.isEmpty()) return;
        JobScheduler scheduler = (JobScheduler) context.getSystemService(JOB_SCHEDULER_SERVICE);
        if (scheduler == null) return;
        PersistableBundle extras = new PersistableBundle();
        extras.putString(CONFIG, config);
        extras.putString(PREFERENCES, preferences);
        ComponentName service = new ComponentName(context, SkydeckRefreshJob.class);
        try {
            if (!pending(scheduler, PERIODIC)) {
                int result = scheduler.schedule(new JobInfo.Builder(PERIODIC, service)
                    .setRequiredNetworkType(JobInfo.NETWORK_TYPE_ANY).setPersisted(true)
                    .setBackoffCriteria(5 * 60 * 1000L, JobInfo.BACKOFF_POLICY_EXPONENTIAL)
                    .setPeriodic(INTERVAL).setExtras(extras).build());
                if (result != JobScheduler.RESULT_SUCCESS) Log.w(TAG, "Periodic scheduling failed");
            }
            // Prompt a catch-up when a widget is first added or the app starts.
            // Check the timestamp before scheduling so the 30-minute widget
            // render callback doesn't create unnecessary native processes.
            if (SkydeckWidget.isStale(context) && !pending(scheduler, IMMEDIATE)) {
                int result = scheduler.schedule(new JobInfo.Builder(IMMEDIATE, service)
                    .setRequiredNetworkType(JobInfo.NETWORK_TYPE_ANY)
                    .setBackoffCriteria(5 * 60 * 1000L, JobInfo.BACKOFF_POLICY_EXPONENTIAL)
                    .setMinimumLatency(0).setExtras(extras).build());
                if (result != JobScheduler.RESULT_SUCCESS) Log.w(TAG, "Catch-up scheduling failed");
            }
        } catch (RuntimeException e) { Log.w(TAG, "Could not schedule widget refresh", e); }
    }

    private static boolean pending(JobScheduler scheduler, int id) {
        // getPendingJob was added in API 24; Skydeck supports API 23 too.
        for (JobInfo job : scheduler.getAllPendingJobs()) if (job.getId() == id) return true;
        return false;
    }

    private static boolean hasWidgets(Context context) {
        return AppWidgetManager.getInstance(context)
            .getAppWidgetIds(new ComponentName(context, SkydeckWidget.class)).length > 0;
    }

    static void cancel(Context context) {
        JobScheduler scheduler = (JobScheduler) context.getSystemService(JOB_SCHEDULER_SERVICE);
        if (scheduler != null) { scheduler.cancel(PERIODIC); scheduler.cancel(IMMEDIATE); }
    }

    @Override public boolean onStartJob(JobParameters params) {
        if (!hasWidgets(this)) return false;
        String config = params.getExtras().getString(CONFIG, "");
        String preferences = params.getExtras().getString(PREFERENCES, "");
        File state = new File(new File(getFilesDir(), "skydeck"), "state.json");
        if (config.isEmpty() || preferences.isEmpty()) return false;
        final DownloadBatch batch = new DownloadBatch();
        active.put(params.getJobId(), batch);
        new Thread(() -> {
            boolean retry = true;
            try {
                loadNative(this);
                retry = refreshNative(config, preferences, state.getAbsolutePath(), batch) != 0;
            } catch (LinkageError | RuntimeException e) {
                Log.w(TAG, "Background native forecast failed", e);
            }
            final boolean retryResult = retry;
            main.post(() -> {
                if (active.get(params.getJobId()) != batch) return;
                active.remove(params.getJobId());
                // Always rerender: a network error leaves the previous timestamp
                // and the widget can now explicitly show stale data.
                SkydeckWidget.refresh(this);
                jobFinished(params, retryResult && hasWidgets(this));
            });
        }, "SkydeckForecastJob").start();
        return true;
    }

    @Override public boolean onStopJob(JobParameters params) {
        DownloadBatch batch = active.remove(params.getJobId());
        if (batch != null) batch.cancel();
        return hasWidgets(this);
    }

    private static synchronized void loadNative(SkydeckRefreshJob service) {
        // QtCore's JNI_OnLoad obtains the service/context and class loader from
        // QtNative. QtLoader would ordinarily set these while starting an
        // activity; supply them explicitly in this dedicated :weather process.
        QtNative.setClassLoader(service.getClassLoader());
        QtNative.setService(service);
        if (nativeLoaded) return;
        // The current APK is ARM64. Load QtCore explicitly to run its JNI_OnLoad;
        // the application library links the exact common native forecast engine.
        // No Qt activity or GUI event loop is launched in this process.
        System.loadLibrary("Qt6Core_arm64-v8a");
        System.loadLibrary("skydeck_arm64-v8a");
        nativeLoaded = true;
    }

    private static native int refreshNative(String config, String preferences, String state, DownloadBatch batch);

    // Called by JNI on a dedicated worker, never on a broadcast receiver or UI
    // thread. Bounded concurrent requests and a deadline protect battery/memory.
    static final class DownloadBatch {
        private final AtomicBoolean cancelled = new AtomicBoolean(false);
        private volatile ExecutorService executor;
        public boolean isCancelled() { return cancelled.get(); }
        void cancel() {
            cancelled.set(true);
            ExecutorService pool = executor;
            if (pool != null) pool.shutdownNow();
        }
        public byte[][] download(String[] urls) {
            byte[][] result = new byte[urls.length][];
            if (isCancelled()) return result;
            ExecutorService pool = Executors.newFixedThreadPool(4);
            executor = pool;
            try {
                List<Callable<byte[]>> requests = new ArrayList<>();
                for (String url : urls) requests.add(() -> fetch(url));
                if (isCancelled()) return result;
                List<Future<byte[]>> futures = pool.invokeAll(requests, 90, TimeUnit.SECONDS);
                for (int i = 0; i < futures.size(); ++i)
                    if (!futures.get(i).isCancelled()) {
                        try { result[i] = futures.get(i).get(); } catch (Exception ignored) { }
                    }
            } catch (InterruptedException e) { Thread.currentThread().interrupt(); }
            catch (RuntimeException ignored) { /* Job cancellation races executor startup. */ }
            finally { pool.shutdownNow(); executor = null; }
            return result;
        }
        private byte[] fetch(String address) {
            if (isCancelled()) return null;
            HttpURLConnection connection = null;
            try {
                URL url = new URL(address);
                if (!"https".equals(url.getProtocol())) return null;
                connection = (HttpURLConnection) url.openConnection();
                connection.setConnectTimeout(12000);
                connection.setReadTimeout(12000);
                connection.setRequestProperty("User-Agent", "Skydeck/0.4.1");
                connection.setRequestProperty("Accept", "application/json, application/xml, text/xml, */*");
                if (connection.getResponseCode() != 200) return null;
                try (InputStream input = connection.getInputStream(); ByteArrayOutputStream output = new ByteArrayOutputStream()) {
                    byte[] buffer = new byte[8192];
                    for (int count; (count = input.read(buffer)) != -1;) {
                        if (isCancelled() || Thread.currentThread().isInterrupted() || output.size() + count > 4 * 1024 * 1024)
                            return null;
                        output.write(buffer, 0, count);
                    }
                    return output.toByteArray();
                }
            } catch (Exception e) { return null; }
            finally { if (connection != null) connection.disconnect(); }
        }
    }
}

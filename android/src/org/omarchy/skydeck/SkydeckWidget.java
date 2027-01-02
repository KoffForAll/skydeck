package org.omarchy.skydeck;

import android.app.PendingIntent;
import android.appwidget.AppWidgetManager;
import android.appwidget.AppWidgetProvider;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.util.Log;
import android.view.View;
import android.widget.RemoteViews;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.text.ParseException;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;

/**
 * The 4x4 home screen widget.
 *
 * A widget is a RemoteViews layout, so it cannot host QML. It reads the same
 * state.json the app writes (the C++ side passes the exact path, which is
 * getFilesDir()/skydeck/state.json), so the widget shows whatever the last
 * refresh produced even when the app process is gone. The independent job
 * updates that cache with the same native weather engine.
 */
public class SkydeckWidget extends AppWidgetProvider {

    private static final String TAG = "SkydeckWidget";
    private static final String STATE_DIR = "skydeck";
    private static final String STATE_FILE = "state.json";
    /** Hourly columns baked into widget_skydeck.xml (two rows of six). */
    private static final int HOURS = 12;

    /** Called from C++ (main.cpp) after every finished refresh. */
    public static void refresh(Context context) {
        AppWidgetManager manager = AppWidgetManager.getInstance(context);
        ComponentName self = new ComponentName(context, SkydeckWidget.class);
        int[] ids = manager.getAppWidgetIds(self);
        for (int id : ids)
            update(context, manager, id);
    }

    @Override
    public void onUpdate(Context context, AppWidgetManager manager, int[] ids) {
        for (int id : ids)
            update(context, manager, id);
        SkydeckRefreshJob.schedule(context);
    }

    @Override public void onEnabled(Context context) {
        SkydeckRefreshJob.schedule(context);
    }

    @Override public void onDisabled(Context context) {
        SkydeckRefreshJob.cancel(context);
    }

    private static void update(Context context, AppWidgetManager manager, int id) {
        RemoteViews views = new RemoteViews(context.getPackageName(), R.layout.widget_skydeck);
        String language = widgetLanguage(context);
        bindPlaceholder(views, language);

        JSONObject state = readState(context);
        if (state != null)
            bindState(context, views, state, language);

        // Tapping anywhere opens the app.
        Intent launch = context.getPackageManager().getLaunchIntentForPackage(context.getPackageName());
        if (launch != null) {
            launch.setFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TOP);
            PendingIntent pending = PendingIntent.getActivity(context, 0, launch,
                    PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE);
            views.setOnClickPendingIntent(R.id.widget_root, pending);
        }

        manager.updateAppWidget(id, views);
    }

    private static void bindPlaceholder(RemoteViews views, String language) {
        views.setTextViewText(R.id.widget_place, "SKYDECK");
        views.setTextViewText(R.id.widget_temp, "--°");
        views.setTextViewText(R.id.widget_label, localize(language, "No data yet — open Skydeck", "Ei tietoja — avaa Skydeck", "Keine Daten — Skydeck öffnen"));
        views.setTextViewText(R.id.widget_feels_title, localize(language, "FEELS", "TUNTUU", "GEFÜHLT"));
        views.setTextViewText(R.id.widget_wind_title, localize(language, "WIND", "TUULI", "WIND"));
        views.setTextViewText(R.id.widget_humid_title, localize(language, "HUMID", "KOSTEUS", "FEUCHTE"));
        views.setTextViewText(R.id.widget_updated, "");
        views.setTextViewText(R.id.widget_feels, "—");
        views.setTextViewText(R.id.widget_wind, "—");
        views.setTextViewText(R.id.widget_humid, "—");
        for (int i = 0; i < 4; ++i)
            views.setViewVisibility(day(i), View.GONE);
        for (int i = 0; i < HOURS; ++i)
            views.setViewVisibility(hour(i), View.GONE);
    }

    private static void bindState(Context context, RemoteViews views, JSONObject state, String language) {
        Locale languageLocale = Locale.forLanguageTag(language);
        // Prefer the home place; fall back to whichever place has data.
        JSONObject local = state.optJSONObject("local");
        JSONObject place = null;
        JSONArray locations = state.optJSONArray("locations");
        if (locations != null) {
            for (int i = 0; i < locations.length(); ++i) {
                JSONObject candidate = locations.optJSONObject(i);
                if (candidate == null || !candidate.optBoolean("ok"))
                    continue;
                if (place == null)
                    place = candidate;
                if (candidate.optBoolean("home")) {
                    place = candidate;
                    break;
                }
            }
        }

        // The name has to come from the same object as the numbers: when the
        // home place has no data the widget shows another place's figures, and
        // labelling those with the home town's name is worse than moving both.
        String name = place != null ? place.optString("name", "") : "";
        if (name.isEmpty() && local != null)
            name = local.optString("name", "");
        if (!name.isEmpty())
            views.setTextViewText(R.id.widget_place, name.toUpperCase(Locale.getDefault()));

        JSONObject current = place != null ? place.optJSONObject("current") : null;
        if (current != null) {
            views.setTextViewText(R.id.widget_temp, Math.round(current.optDouble("temp", 0)) + "°");
            views.setTextViewText(R.id.widget_label, condition(language, current));
        } else if (local != null && local.has("temp")) {
            views.setTextViewText(R.id.widget_temp, Math.round(local.optDouble("temp", 0)) + "°");
            views.setTextViewText(R.id.widget_label, condition(language, local));
        } else {
            views.setTextViewText(R.id.widget_label, localize(language, "No forecast available", "Ei sääennustetta", "Keine Vorhersage verfügbar"));
        }

        if (current != null) {
            views.setTextViewText(R.id.widget_feels, Math.round(current.optDouble("feels")) + "°");
            boolean metersPerSecond = "m/s".equals(state.optString("windUnit"));
            double wind = current.optDouble("wind");
            String windText = metersPerSecond
                ? String.format(languageLocale, "%.1f m/s", wind / 3.6)
                : Math.round(wind) + " km/h";
            views.setTextViewText(R.id.widget_wind, windText);
            views.setTextViewText(R.id.widget_humid, Math.round(current.optDouble("humidity")) + "%");
        }

        // Next HOURS forecast hours, skipping the ones already in the past:
        // hourly[] starts at local midnight, so the array has to be filtered by
        // time rather than by index.
        JSONArray hourly = place != null ? place.optJSONArray("hourly") : null;
        int hours = 0;
        if (hourly != null) {
            long now = System.currentTimeMillis() / 1000L - 1800L;
            SimpleDateFormat clock = new SimpleDateFormat("HH", languageLocale);
            for (int i = 0; i < hourly.length() && hours < HOURS; ++i) {
                JSONObject slot = hourly.optJSONObject(i);
                if (slot == null || slot.optLong("time", 0) < now)
                    continue;
                views.setTextViewText(hourTime(hours),
                        clock.format(new Date(slot.optLong("time") * 1000L)));
                views.setTextViewText(hourTemp(hours), Math.round(slot.optDouble("temp")) + "°");
                views.setTextViewText(hourPrecip(hours), Math.round(slot.optDouble("precip")) + "%");
                views.setViewVisibility(hour(hours), View.VISIBLE);
                ++hours;
            }
        }
        for (int i = hours; i < HOURS; ++i)
            views.setViewVisibility(hour(i), View.GONE);

        JSONArray daily = place != null ? place.optJSONArray("daily") : null;
        int shown = 0;
        if (daily != null) {
            SimpleDateFormat key = new SimpleDateFormat("yyyy-MM-dd", Locale.US);
            SimpleDateFormat out = new SimpleDateFormat("EEE", languageLocale);
            for (int i = 0; i < daily.length() && shown < 4; ++i) {
                JSONObject day = daily.optJSONObject(i);
                if (day == null || !day.has("max") || !day.has("min"))
                    continue;

                String label = formatDay(day.optString("date", ""), key, out);
                views.setTextViewText(dayName(shown), label);
                views.setTextViewText(dayMax(shown), Math.round(day.optDouble("max")) + "°");
                views.setTextViewText(dayMin(shown), Math.round(day.optDouble("min")) + "°");
                views.setViewVisibility(day(shown), View.VISIBLE);
                ++shown;
            }
        }
        for (int i = shown; i < 4; ++i)
            views.setViewVisibility(day(i), View.GONE);

        long updated = state.optLong("updated", 0);
        if (updated > 0) {
            SimpleDateFormat clock = new SimpleDateFormat("d.M. HH:mm", languageLocale);
            String label = isStaleTimestamp(updated)
                ? localize(language, "Old forecast ", "Vanha ennuste ", "Alte Vorhersage ")
                : localize(language, "Updated ", "Päivitetty ", "Aktualisiert ");
            views.setTextViewText(R.id.widget_updated, label + clock.format(new Date(updated * 1000L)));
            views.setTextColor(R.id.widget_updated, isStaleTimestamp(updated) ? 0xffe3b341 : 0xffb0b0b0);
        } else {
            views.setTextViewText(R.id.widget_updated, "");
        }
    }

    private static String widgetLanguage(Context context) {
        File file = new File(new File(context.getFilesDir(), STATE_DIR), "language");
        String preference = "auto";
        try (FileInputStream in = new FileInputStream(file)) {
            byte[] data = new byte[65];
            int count = in.read(data);
            if (count > 0 && count < data.length)
                preference = new String(data, 0, count, StandardCharsets.UTF_8).trim();
        } catch (Exception ignored) {}
        String code = preference.equals("auto") ? Locale.getDefault().getLanguage() : preference;
        return code.equals("fi") || code.equals("de") ? code : "en";
    }

    private static String localize(String lang, String en, String fi, String de) {
        return lang.equals("fi") ? fi : lang.equals("de") ? de : en;
    }

    private static String condition(String lang, JSONObject data) {
        int code = data.optInt("code", -1);
        switch (code) {
        case 0: return localize(lang, "Clear sky", "Selkeää", "Klarer Himmel");
        case 1: return localize(lang, "Mainly clear", "Enimmäkseen selkeää", "Überwiegend klar");
        case 2: return localize(lang, "Partly cloudy", "Puolipilvistä", "Teilweise bewölkt");
        case 3: return localize(lang, "Overcast", "Pilvistä", "Bedeckt");
        case 45: case 48: return localize(lang, "Fog", "Sumua", "Nebel");
        case 51: case 53: case 55: case 56: case 57: return localize(lang, "Drizzle", "Tihkusadetta", "Nieselregen");
        case 61: case 63: case 65: case 66: case 67: return localize(lang, "Rain", "Sadetta", "Regen");
        case 71: case 73: case 75: case 77: return localize(lang, "Snow", "Lumisadetta", "Schnee");
        case 80: case 81: case 82: return localize(lang, "Rain showers", "Sadekuuroja", "Regenschauer");
        case 85: case 86: return localize(lang, "Snow showers", "Lumikuuroja", "Schneeschauer");
        case 95: return localize(lang, "Thunderstorm", "Ukkosta", "Gewitter");
        case 96: case 99: return localize(lang, "Thunderstorm with hail", "Ukkosta ja rakeita", "Gewitter mit Hagel");
        case -1: return data.optString("label", "");
        default: return localize(lang, "Unknown", "Tuntematon", "Unbekannt");
        }
    }

    private static String formatDay(String iso, SimpleDateFormat key, SimpleDateFormat out) {
        if (iso == null || iso.isEmpty())
            return "";
        try {
            Date date = key.parse(iso);
            return date != null ? out.format(date) : "";
        } catch (ParseException e) {
            return iso;
        }
    }

    static boolean isStale(Context context) {
        JSONObject state = readState(context);
        return state == null || isStaleTimestamp(state.optLong("updated", 0));
    }

    private static boolean isStaleTimestamp(long updated) {
        long age = System.currentTimeMillis() / 1000L - updated;
        return updated <= 0 || age < -60 || age >= 15 * 60;
    }

    private static JSONObject readState(Context context) {
        File file = new File(new File(context.getFilesDir(), STATE_DIR), STATE_FILE);
        final int max = 16 * 1024 * 1024;
        if (!file.isFile() || file.length() > max) return null;
        try (InputStream in = new FileInputStream(file); ByteArrayOutputStream out = new ByteArrayOutputStream()) {
            byte[] buffer = new byte[8192];
            for (int read; (read = in.read(buffer)) != -1;) {
                if (out.size() + read > max) return null;
                out.write(buffer, 0, read);
            }
            return new JSONObject(new String(out.toByteArray(), StandardCharsets.UTF_8));
        } catch (Exception e) {
            Log.w(TAG, "Could not read " + file + ": " + e.getMessage());
            return null;
        }
    }

        /** The RemoteViews id tables; RemoteViews cannot look these up by name. */
    private static final int[] HOUR = {
            R.id.widget_hour0, R.id.widget_hour1, R.id.widget_hour2, R.id.widget_hour3,
            R.id.widget_hour4, R.id.widget_hour5, R.id.widget_hour6, R.id.widget_hour7,
            R.id.widget_hour8, R.id.widget_hour9, R.id.widget_hour10, R.id.widget_hour11};

    private static final int[] HOUR_TIME = {
            R.id.widget_hour0_time, R.id.widget_hour1_time, R.id.widget_hour2_time,
            R.id.widget_hour3_time, R.id.widget_hour4_time, R.id.widget_hour5_time,
            R.id.widget_hour6_time, R.id.widget_hour7_time, R.id.widget_hour8_time,
            R.id.widget_hour9_time, R.id.widget_hour10_time, R.id.widget_hour11_time};

    private static final int[] HOUR_TEMP = {
            R.id.widget_hour0_temp, R.id.widget_hour1_temp, R.id.widget_hour2_temp,
            R.id.widget_hour3_temp, R.id.widget_hour4_temp, R.id.widget_hour5_temp,
            R.id.widget_hour6_temp, R.id.widget_hour7_temp, R.id.widget_hour8_temp,
            R.id.widget_hour9_temp, R.id.widget_hour10_temp, R.id.widget_hour11_temp};

    private static final int[] HOUR_PRECIP = {
            R.id.widget_hour0_precip, R.id.widget_hour1_precip, R.id.widget_hour2_precip,
            R.id.widget_hour3_precip, R.id.widget_hour4_precip, R.id.widget_hour5_precip,
            R.id.widget_hour6_precip, R.id.widget_hour7_precip, R.id.widget_hour8_precip,
            R.id.widget_hour9_precip, R.id.widget_hour10_precip, R.id.widget_hour11_precip};

    private static int hour(int index) {
        return HOUR[index];
    }

    private static int hourTime(int index) {
        return HOUR_TIME[index];
    }

    private static int hourTemp(int index) {
        return HOUR_TEMP[index];
    }

    private static int hourPrecip(int index) {
        return HOUR_PRECIP[index];
    }

    private static int day(int index) {
        return new int[]{R.id.widget_day0, R.id.widget_day1, R.id.widget_day2, R.id.widget_day3}[index];
    }

    private static int dayName(int index) {
        return new int[]{R.id.widget_day0_name, R.id.widget_day1_name,
                R.id.widget_day2_name, R.id.widget_day3_name}[index];
    }

    private static int dayMax(int index) {
        return new int[]{R.id.widget_day0_max, R.id.widget_day1_max,
                R.id.widget_day2_max, R.id.widget_day3_max}[index];
    }

    private static int dayMin(int index) {
        return new int[]{R.id.widget_day0_min, R.id.widget_day1_min,
                R.id.widget_day2_min, R.id.widget_day3_min}[index];
    }
}

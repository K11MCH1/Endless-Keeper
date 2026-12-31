package org.keeperrecomped.launcher;

import android.content.Context;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.util.Locale;
import org.json.JSONArray;
import org.json.JSONObject;

/** Local launcher text only. Game codes, builds, filenames and player content stay unchanged. */
final class LauncherStrings {
    private LauncherStrings() {}

    static JSONObject load(Context context, String language) {
        if ("ENG".equals(language) || !language.matches("[A-Z]{3}"))
            return new JSONObject();
        try (InputStream stream = context.getAssets().open("launcher/locales/" + language + ".json")) {
            return new JSONObject(new String(stream.readAllBytes(), StandardCharsets.UTF_8));
        } catch (Exception error) {
            AppLog.i("Could not load launcher language " + language);
            return new JSONObject();
        }
    }

    static String label(JSONObject strings, String text) {
        return strings.optString(text, text);
    }

    static String progress(JSONObject strings, JSONObject event) {
        String template = label(strings, event.optString("label"));
        JSONArray args = event.optJSONArray("labelArgs");
        if (args == null)
            return template;
        Object[] values = new Object[args.length()];
        for (int i = 0; i < values.length; ++i)
            values[i] = args.optString(i);
        return String.format(Locale.ROOT, template, values);
    }
}

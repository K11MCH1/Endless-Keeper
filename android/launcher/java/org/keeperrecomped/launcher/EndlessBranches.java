package org.keeperrecomped.launcher;

import android.content.Context;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.pm.Signature;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.Arrays;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;

/** Endless Keeper builds only. The KeeperFX data channel stays independent. */
final class EndlessBranches {
    private static final Pattern APK = Pattern.compile("EndlessKeeper-(\\d+_\\d+_\\d+)-(\\d+(?:\\.\\d+)?)-(Alpha|Beta)\\.apk");
    private static final String API = "https://api.github.com/repos/K11MCH1/Endless-Keeper/releases";

    static String selected(Context c, JSONObject state) {
        return state.optString("endless_build", Prepare.appVersion(c));
    }

    static JSONObject local(JSONObject state) {
        JSONObject local = state.optJSONObject("engine");
        return local != null && new File(local.optString("lib")).isFile() ? local : null;
    }

    static JSONArray list(String branch) throws Exception {
        JSONArray builds = new JSONArray();
        if ("Alpha".equals(branch)) {
            JSONObject r = new JSONObject(Net.getString(API + "/tags/alpha-builds"));
            JSONArray assets = new JSONArray();
            for (int page=1; ; page++) {
                JSONArray batch = new JSONArray(Net.getString(API + "/" + r.getLong("id") + "/assets?per_page=100&page=" + page));
                for (int i=0; i<batch.length(); i++) assets.put(batch.getJSONObject(i));
                if (batch.length()<100) break;
            }
            addPairs(builds, assets, branch, "alpha-builds");
        } else if ("Beta".equals(branch)) {
            JSONArray releases = new JSONArray(Net.getString(Prepare.ENDLESS_API));
            for (int i=0; i<releases.length(); i++) {
                JSONObject r = releases.getJSONObject(i);
                if (!r.optBoolean("draft") && r.optString("tag_name").endsWith("-beta"))
                    addPairs(builds, r.getJSONArray("assets"), branch, r.getString("tag_name"));
            }
        } else throw new IOException("Choose Alpha or Beta.");
        return builds;
    }

    static void addPairs(JSONArray builds, JSONArray assets, String branch, String tag) throws Exception {
        for (int i=0; i<assets.length(); ++i) {
            JSONObject app = assets.getJSONObject(i);
            Matcher match = APK.matcher(app.optString("name"));
            if (!match.matches() || !branch.equals(match.group(3))) continue;
            String version = match.group(1).replace('_','.') + "-" + match.group(2) + " " + branch;
            String patch = "endless-keeper-" + match.group(1) + "-" + match.group(2) + "-" + branch + "-patch.zip";
            for (int k=0; k<assets.length(); k++) {
                JSONObject data = assets.getJSONObject(k);
                if (!patch.equals(data.optString("name"))) continue;
                if (!app.optString("digest").matches("sha256:[0-9a-f]{64}") ||
                    !data.optString("digest").matches("sha256:[0-9a-f]{64}")) continue;
                String label = version;
                String buildLabel = data.optString("label");
                if (buildLabel.startsWith("Deathmatch - ")) label += " · Deathmatch";
                else if (buildLabel.startsWith("Hellhound - ") || app.optString("label").startsWith("Hellhound - "))
                    label += " · Hellhound";
                builds.put(new JSONObject().put("version",version).put("label",label).put("tag",tag)
                        .put("apk",app.getString("name")).put("patch",patch)
                        .put("apkHash",app.getString("digest")).put("patchHash",data.getString("digest")));
                break;
            }
        }
    }

    static JSONObject lookup(String version) throws Exception {
        JSONArray choices = list(version.endsWith(" Alpha") ? "Alpha" : "Beta");
        for (int i=0; i<choices.length(); ++i)
            if (version.equals(choices.getJSONObject(i).getString("version"))) return choices.getJSONObject(i);
        throw new IOException("No matching Android build and data patch for " + version);
    }

    /** Never run a library from a PC patch or an APK with a different signing identity. */
    static File engine(Context c, File apk, String version) throws Exception {
        PackageManager pm = c.getPackageManager();
        int flags = PackageManager.GET_SIGNING_CERTIFICATES;
        PackageInfo archive = pm.getPackageArchiveInfo(apk.getPath(), flags);
        PackageInfo self = pm.getPackageInfo(c.getPackageName(), flags);
        if (archive == null || !self.packageName.equals(archive.packageName) || !version.equals(archive.versionName)
                || archive.signingInfo == null || self.signingInfo == null)
            throw new IOException("Unexpected Android package or version.");
        Signature[] expected = self.signingInfo.getApkContentsSigners();
        if (expected.length == 0 || !Arrays.equals(expected, archive.signingInfo.getApkContentsSigners()))
            throw new IOException("This Android build has a different signer.");
        File dir = new File(c.getFilesDir(), "branches/" + version.replace(' ', '-'));
        dir.mkdirs();
        File lib = new File(dir, "libkeeperfx.so");
        try (ZipFile zip = new ZipFile(apk)) {
            ZipEntry entry = zip.getEntry("lib/arm64-v8a/libkeeperfx.so");
            if (entry == null) throw new IOException("No ARM64 engine in the selected build.");
            try (InputStream in = zip.getInputStream(entry)) {
                File tmp = new File(dir, "engine.tmp");
                Files.copy(in, tmp.toPath(), StandardCopyOption.REPLACE_EXISTING);
                if (!tmp.setReadOnly() || !tmp.renameTo(lib)) throw new IOException("Cannot stage the engine.");
            }
        }
        return lib;
    }
}

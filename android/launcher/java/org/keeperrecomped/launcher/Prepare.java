package org.keeperrecomped.launcher;

import android.app.ActivityManager;
import android.content.ContentResolver;
import android.content.ContentValues;
import android.content.Context;
import android.os.Environment;
import android.provider.MediaStore;
import android.webkit.MimeTypeMap;
import android.net.Uri;
import android.util.Log;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Date;
import java.util.Enumeration;
import java.util.List;
import java.util.Locale;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;

/**
 * The Prepare &amp; Build pipeline and the other long tasks (updates, workshop
 * installs). Runs on PrepareService's worker thread and reports progress as JSON.
 *
 * Prepare: import the picked folder → KeeperFX stable "complete" release (unless a
 * KeeperFX folder was imported) → the 20 original DK files KeeperFX needs → alpha
 * patch (Alpha channel) → keeperfx.cfg → the classic root for Play Original.
 * Windows binaries in KeeperFX archives are never extracted: the Android engine is
 * the APK's native library.
 */
final class Prepare {
    static final String TAG = "KeeperLauncher";

    interface Listener {
        void update(JSONObject progress);
    }

    static final class Cancelled extends IOException {
        Cancelled() { super("Cancelled"); }
    }

    // The original files KeeperFX itself does not ship (from the KeeperFX launcher's dkfiles.cpp).
    static final String[] DK_DATA = {"bluepal.dat", "bluepall.dat", "dogpal.pal", "hitpall.dat", "lightng.pal",
            "redpal.col", "redpall.dat", "slab0-0.dat", "slab0-1.dat", "vampal.pal", "whitepal.col"};
    static final String[] DK_SOUND = {"atmos1.sbk", "atmos2.sbk", "bullfrog.sbk"};
    static final String[] DK_MUSIC = {"keeper02.ogg", "keeper03.ogg", "keeper04.ogg", "keeper05.ogg", "keeper06.ogg", "keeper07.ogg"};

    private final Context ctx;
    private final Settings settings;
    private final KfxApi api;
    private final Listener listener;
    private volatile boolean cancelled;
    private String task = "prepare";
    private int base, span; // current step's slice of the overall bar
    private String label = "";
    // Keep values separate so the WebView can switch languages during a transfer.
    private Object[] labelArgs = {};

    Prepare(Context context, Listener listener) {
        this.ctx = context.getApplicationContext();
        this.settings = new Settings(ctx);
        this.api = new KfxApi(ctx);
        this.listener = listener;
    }

    void cancel() { cancelled = true; }

    boolean isCancelled() { return cancelled; }

    private void check() throws Cancelled {
        if (cancelled)
            throw new Cancelled();
    }

    private void step(int from, int to, String text, Object... args) throws Cancelled {
        check();
        base = from;
        span = to - from;
        label = text;
        labelArgs = args;
        emit(0, null);
        AppLog.i("step " + (args.length == 0 ? text : String.format(Locale.ROOT, text, args)));
    }

    private void finish(String text, Object... args) {
        base = 100;
        span = 0;
        label = text;
        labelArgs = args;
        emit(1, null);
    }

    private void emit(double fraction, String detail, Object... args) {
        try {
            JSONObject p = new JSONObject();
            p.put("task", task).put("running", true).put("label", label)
                    .put("percent", Math.min(100, base + (int) Math.round(span * Math.max(0, Math.min(1, fraction)))));
            if (labelArgs.length > 0)
                p.put("labelArgs", new JSONArray(labelArgs));
            if (args.length > 0)
                p.put("detailArgs", new JSONArray(args));
            if (detail != null)
                p.put("detail", detail);
            listener.update(p);
        } catch (JSONException ignored) {
        }
    }

    static String mb(long bytes) {
        return String.format(Locale.ROOT, "%.1f MB", bytes / 1048576.0);
    }

    // ---- Import and export of the KeeperFX game data (Advanced > Maintenance; Endless Keeper, 2026-11-19) ----

    /**
     * Copies a KeeperFX folder the player picked (from a PC, or an earlier export) over the game's own (files/kfx),
     * as Prepare does with one: Windows binaries, symbol maps and logs stay out, and the app's own keeperfx.cfg stays
     * (the launcher writes its settings into it at every start).
     */
    void importKfx(Uri tree) throws Exception {
        task = "kfx_import";
        step(0, 5, "Reading the chosen folder");
        Importer importer = new Importer(ctx.getContentResolver(), tree);
        Importer.Found found = importer.find();
        if (!found.keeperfx)
            throw new IOException("That is not a KeeperFX folder: pick the folder that holds fxdata, data and sound.");
        emit(0, "Found %s in %s (%s files, %s)", "KeeperFX", found.path, found.files, mb(found.bytes));
        File kfx = Paths.kfx(ctx);
        File cfg = new File(kfx, "keeperfx.cfg");
        byte[] keptCfg = cfg.isFile() ? Files.readAllBytes(cfg.toPath()) : null;
        step(5, 100, "Importing KeeperFX data");
        try {
            importer.copy(found, kfx, (done, total, file) -> {
                emit(total > 0 ? (double) done / total : 0, mb(done) + " / " + mb(total) + "  " + file);
                return !cancelled;
            });
        } finally {
            if (keptCfg != null)
                Files.write(cfg.toPath(), keptCfg);
        }
        State.put(ctx, "kfx_imported_at", now());
        step(100, 100, "KeeperFX data imported (%s files)", found.files);
    }

    /**
     * Copies the game's KeeperFX folder (files/kfx) to Download/"&lt;app&gt; KeeperFX data &lt;date&gt;" on the internal
     * storage, through MediaStore (no storage permission needed), file by file.
     */
    void exportKfx() throws Exception {
        task = "kfx_export";
        File kfx = Paths.kfx(ctx);
        if (!new File(kfx, "fxdata").isDirectory())
            throw new IOException("There is no KeeperFX game data to export yet.");
        step(0, 3, "Listing the game data");
        List<File> files = new ArrayList<>();
        long total = listFiles(kfx, files);
        String label = ctx.getApplicationInfo().loadLabel(ctx.getPackageManager()).toString();
        String folder = Environment.DIRECTORY_DOWNLOADS + "/" + label + " KeeperFX data "
                + new SimpleDateFormat("yyyy-MM-dd HH-mm", Locale.ROOT).format(new Date());
        step(3, 100, "Exporting to %s", folder);
        ContentResolver resolver = ctx.getContentResolver();
        long done = 0;
        byte[] buf = new byte[1 << 18];
        for (File f : files) {
            check();
            String rel = kfx.toPath().relativize(f.getParentFile().toPath()).toString().replace('\\', '/');
            String ext = MimeTypeMap.getFileExtensionFromUrl(f.getName().replace(' ', '_'));
            String mime = ext == null || ext.isEmpty() ? null : MimeTypeMap.getSingleton().getMimeTypeFromExtension(ext.toLowerCase(Locale.ROOT));
            ContentValues v = new ContentValues();
            v.put(MediaStore.MediaColumns.DISPLAY_NAME, f.getName());
            v.put(MediaStore.MediaColumns.RELATIVE_PATH, folder + (rel.isEmpty() ? "" : "/" + rel));
            v.put(MediaStore.MediaColumns.MIME_TYPE, mime != null ? mime : "application/octet-stream");
            v.put(MediaStore.MediaColumns.IS_PENDING, 1);
            Uri uri = resolver.insert(MediaStore.Downloads.EXTERNAL_CONTENT_URI, v);
            if (uri == null)
                throw new IOException("Cannot create " + (rel.isEmpty() ? "" : rel + "/") + f.getName() + " in Download");
            try (InputStream in = new FileInputStream(f); OutputStream o = resolver.openOutputStream(uri)) {
                if (o == null)
                    throw new IOException("Cannot write " + f.getName() + " in Download");
                int r;
                while ((r = in.read(buf)) > 0) {
                    o.write(buf, 0, r);
                    done += r;
                }
            } catch (IOException e) {
                resolver.delete(uri, null, null);
                throw e;
            }
            ContentValues ready = new ContentValues();
            ready.put(MediaStore.MediaColumns.IS_PENDING, 0);
            resolver.update(uri, ready, null, null);
            emit(total > 0 ? (double) done / total : 0, mb(done) + " / " + mb(total) + "  " + f.getName());
        }
        step(100, 100, "Exported to %s", "Internal storage/" + folder);
    }

    /** Every file under dir (no links), largest first does not matter: the order of the listing. @return their bytes */
    private static long listFiles(File dir, List<File> out) throws IOException {
        long bytes = 0;
        File[] list = dir.listFiles();
        if (list == null)
            return 0;
        for (File f : list) {
            if (Files.isSymbolicLink(f.toPath()))
                continue;
            if (f.isDirectory()) {
                bytes += listFiles(f, out);
            } else if (f.isFile() && !f.getName().endsWith(".part") && !f.getName().endsWith(".tmp")) {
                out.add(f);
                bytes += f.length();
            }
        }
        return bytes;
    }

    // ---- Prepare & Build ----

    void prepare(Uri tree) throws Exception {
        task = "prepare";
        JSONObject state = State.load(ctx);
        File dk = Paths.dk(ctx), kfx = Paths.kfx(ctx);
        // Endless Keeper (2026-11-22): never a KeeperFX folder as the base, also for a game imported that way before
        // (the stable release is downloaded over it below).
        boolean kfxFromFolder = false;
        if (state.optBoolean("kfx_from_folder"))
            State.put(ctx, "kfx_from_folder", false);

        if (tree != null) {
            step(0, 25, "Reading the game folder");
            Importer importer = new Importer(ctx.getContentResolver(), tree);
            Importer.Found found = importer.find();
            emit(0, "Found %s in %s (%s files, %s)", found.keeperfx ? "KeeperFX" : "Dungeon Keeper",
                    found.path, found.files, mb(found.bytes));
            step(0, 25, "Importing Dungeon Keeper");
            int files = found.files;
            Importer.Progress shown = (done, total, file) -> {
                emit(total > 0 ? (double) done / total : 0, mb(done) + " / " + mb(total) + "  " + file);
                return !cancelled;
            };
            if (found.keeperfx) {
                // Endless Keeper (2026-11-22): from a KeeperFX folder (a PC's, GOG's) only its Dungeon Keeper files,
                // as the Windows setup does; the KeeperFX base is the stable release downloaded below, so its
                // sounds and other base files are the version Endless Keeper is built on.
                java.util.Set<String> wanted = new java.util.HashSet<>();
                for (String f : DK_DATA)
                    wanted.add("data/" + f);
                for (String f : DK_SOUND)
                    wanted.add("sound/" + f);
                for (String f : DK_MUSIC) {
                    wanted.add("music/" + f);
                    wanted.add(f);
                }
                files = importer.copyOnly(found, dk, wanted, shown);
                for (String f : DK_MUSIC) { // music at the top of a folder goes in music/
                    File top = new File(dk, f);
                    if (top.isFile() && !new File(dk, "music/" + f).isFile()) {
                        new File(dk, "music").mkdirs();
                        top.renameTo(new File(dk, "music/" + f));
                    }
                }
            } else {
                importer.copy(found, dk, shown);
            }
            kfxFromFolder = false;
            state = State.load(ctx);
            state.put("source_path", found.path).put("source_uri", tree.toString()).put("source_files", files)
                    .put("kfx_from_folder", false).put("imported_at", now());
            if ("folder".equals(state.optString("kfx_version")))
                state.put("kfx_version", "");
            State.save(ctx, state);
        } else if (!new File(dk, "data/bluepal.dat").isFile() && !new File(kfx, "data/bluepal.dat").isFile()) {
            throw new IOException("Choose your Dungeon Keeper folder first.");
        }

        if (!kfxFromFolder)
            installStable(25, 62);

        step(62, 63, "Adding the original game files");
        copyDkSubset(dk, kfx);

        if ("ALPHA".equals(settings.get("release_channel"))) {
            applyAlpha(63, 68);
        }

        applyEndless(68, 74);

        step(74, 75, "Writing settings");
        fromTemplates(kfx);
        ConfigWriter.write(kfx, settings);

        step(75, 76, "Setting up the original game");
        syncClassic(ctx);

        state = State.load(ctx);
        state.put("prepared", true).put("prepared_at", now());
        State.save(ctx, state);

        // "Build": the engine for exactly this KeeperFX version, compiled on the phone.
        // The game data is ready either way; a failed build leaves the previous engine.
        if (!state.has("branch_engine") && Toolchain.available(ctx) && !engineMatches(ctx, state)) {
            try {
                buildEngineStep(76, 100);
            } catch (Cancelled e) {
                throw e;
            } catch (Exception e) {
                AppLog.e("engine build during prepare failed", e);
                State.put(ctx, "engine_error", e.getMessage());
            }
        }
        finish("Ready");
    }

    // ---- Engine build ----

    /** The installed game data's KeeperFX version: an alpha build, the stable release, or unknown (imported folder). */
    static String dataVersion(JSONObject state) {
        String alpha = state.optString("alpha_version");
        if (!alpha.isEmpty())
            return alpha;
        String stable = state.optString("kfx_version");
        return stable.isEmpty() || "folder".equals(stable) ? "" : stable;
    }

    /** The engine the game will load: phone-built for a KeeperFX version, or the one inside the app. */
    static JSONObject activeEngine(JSONObject state) {
        if (state.optBoolean("use_bundled")) return null;
        if (state.has("endless_build")) return state.optJSONObject("branch_engine");
        return EndlessBranches.local(state);
    }

    static boolean engineMatches(Context c, JSONObject state) {
        String data = dataVersion(state);
        JSONObject engine = activeEngine(state);
        if (data.isEmpty())
            return true;
        if (engine == null) // the app's own engine runs: it fits when it was built for exactly this version
            return data.equals(bundledVersion(c));
        return data.equals(engine.optString("for")) && !kitChanged(c, engine);
    }

    /** The phone-built engine predates this app's Android engine code (an app update): rebuild it. */
    static boolean kitChanged(Context c, JSONObject engine) {
        if (engine == null || "branch".equals(engine.optString("source"))) return false;
        String kit = Toolchain.kitId(c);
        return !kit.isEmpty() && !kit.equals(engine.optString("kit_id"));
    }

    /** Build task ("Rebuild game"): compile the engine for the installed KeeperFX data. */
    void buildEngine() throws Exception {
        task = "build";
        buildEngineStep(0, 100);
        finish("Engine ready");
    }

    private void buildEngineStep(int from, int to) throws Exception {
        File work = new File(EngineBuilder.root(ctx), "work");
        try {
            buildEngineStepIn(work, from, to);
        } finally {
            deleteTree(work); // the source and objects are only inputs, kept neither after success nor failure
        }
    }

    private void buildEngineStepIn(File work, int from, int to) throws Exception {
        JSONObject state = State.load(ctx);
        String version = dataVersion(state);
        if (version.isEmpty())
            throw new IOException("The KeeperFX version of an imported folder is unknown. Choose a version under Game version first.");
        boolean alpha = version.equals(state.optString("alpha_version"));
        String ref;
        if (alpha) {
            ref = state.optString("alpha_commit");
            if (ref.isEmpty()) {
                step(from, from + 2, "Finding KeeperFX %s source", version);
                String runId = state.optString("alpha_run_id");
                if (runId.isEmpty()) {
                    // Installed before run ids were kept: the latest alpha names its run directly.
                    JSONObject latest = api.alpha();
                    if (version.equals(latest.optString("version")))
                        runId = latest.optString("workflow_run_id");
                }
                ref = KfxSource.alphaCommit(runId, state.optString("alpha_title"), state.optString("alpha_date"));
                State.put(ctx, "alpha_commit", ref);
            }
        } else {
            ref = "refs/tags/v" + version;
        }
        int build = 0;
        try {
            build = Integer.parseInt(version.substring(version.lastIndexOf('.') + 1));
        } catch (NumberFormatException ignored) {
        }
        if (!alpha)
            build = 0; // a stable tag: the build number is not part of its version
        int fetchEnd = from + (to - from) * 25 / 100, toolsEnd = from + (to - from) * 35 / 100;
        step(from + 2, fetchEnd, "Downloading KeeperFX %s source", version);
        File src = KfxSource.fetch(ctx, ref, new File(work, "src"), (done, total) -> {
            emit(total > 0 ? (double) done / total : 0, mb(done));
            return !cancelled;
        });
        step(fetchEnd, toolsEnd, "Preparing the compiler");
        Toolchain tc = Toolchain.prepare(ctx);
        final int buildFrom = toolsEnd;
        EngineBuilder builder = new EngineBuilder(ctx, tc, new EngineBuilder.Progress() {
            @Override
            public void stage(String text, double fraction, String detail) throws Cancelled {
                synchronized (Prepare.this) {
                    if (!text.equals(label))
                        step(buildFrom, to, text);
                    emit(fraction, detail);
                }
            }

            @Override
            public boolean cancelled() { return cancelled; }
        });
        long started = System.currentTimeMillis();
        File lib;
        try {
            lib = builder.build(src, work, alpha ? ref : version, version, build);
        } catch (EngineBuilder.Unbuildable e) {
            // Older than the app's engine: it predates the code the Android changes need. Newer: the
            // Android changes need an app update. Either way the verdict holds for this app's kit only.
            boolean older = compareVersions(version, bundledVersion(ctx)) < 0;
            state = State.load(ctx);
            state.put("unbuildable", version).put("unbuildable_older", older).put("unbuildable_kit", Toolchain.kitId(ctx));
            State.save(ctx, state);
            throw older ? new EngineBuilder.Unbuildable("KeeperFX " + version + " is older than the code the Android engine is built on,"
                    + " so it cannot be built for Android.") : e;
        }
        JSONObject engine = new JSONObject().put("lib", lib.getPath()).put("for", version).put("commit", ref)
                .put("label", "KeeperFX " + version).put("kit", tc.recipe.optInt("kit"))
                .put("kit_id", tc.recipe.optString("kit_id")).put("built_at", now())
                .put("seconds", (System.currentTimeMillis() - started) / 1000);
        state = State.load(ctx);
        JSONObject previous = state.optJSONObject("engine");
        state.put("engine", engine).put("unbuildable", "").put("engine_error", "");
        State.save(ctx, state);
        AppLog.i("engine for " + version + " built in " + engine.optLong("seconds") + " s: " + lib);
        // The previous phone-built engine is no longer needed.
        if (previous != null && !lib.getParentFile().getPath().equals(new File(previous.optString("lib")).getParent()))
            deleteTree(new File(previous.optString("lib")).getParentFile());
    }

    /** The KeeperFX version of the engine inside the app (assets/engine.json). */
    static String bundledVersion(Context c) {
        try (java.io.InputStream in = c.getAssets().open("engine.json")) {
            return new JSONObject(KfxSource.read(in)).optString("version");
        } catch (Exception e) {
            return "";
        }
    }

    /** Dotted versions, missing parts as 0: 1.4.0 < 1.4.0.5571 < 1.4.0.5573. */
    static int compareVersions(String a, String b) {
        String[] x = a.split("\\."), y = b.split("\\.");
        for (int i = 0; i < Math.max(x.length, y.length); i++) {
            int p = 0, q = 0;
            try {
                p = i < x.length ? Integer.parseInt(x[i]) : 0;
                q = i < y.length ? Integer.parseInt(y[i]) : 0;
            } catch (NumberFormatException ignored) {
            }
            if (p != q)
                return Integer.compare(p, q);
        }
        return 0;
    }

    /** Deletes a tree without following symbolic links (the classic root is made of them). */
    static void deleteTree(File f) {
        if (f == null)
            return;
        if (f.isDirectory() && !java.nio.file.Files.isSymbolicLink(f.toPath())) {
            File[] list = f.listFiles();
            if (list != null)
                for (File c : list)
                    deleteTree(c);
        }
        f.delete();
    }

    /**
     * The stable "complete" release, when it is newer than the installed one, or
     * when the Stable channel must undo a previously applied alpha patch.
     */
    void installStable(int from, int to) throws Exception {
        installStable(from, to, false);
    }

    /** @param force reinstall even when this stable release is already installed (version changes). */
    void installStable(int from, int to, boolean force) throws Exception {
        File kfx = Paths.kfx(ctx);
        JSONObject state = State.load(ctx);
        JSONObject stable;
        try {
            stable = api.stable();
        } catch (IOException e) {
            if (new File(kfx, "fxdata").isDirectory()) {
                AppLog.w("offline, keeping installed KeeperFX: " + e);
                return;
            }
            throw new IOException("Cannot reach keeperfx.net to download KeeperFX: " + e.getMessage());
        }
        boolean current = stable.optString("version").equals(state.optString("kfx_version")) && new File(kfx, "fxdata").isDirectory();
        boolean undoAlpha = "STABLE".equals(settings.get("release_channel")) && !state.optString("alpha_version").isEmpty();
        if (current && !undoAlpha && !force)
            return;
        if (settings.bool("backup_saves"))
            backupSaves(kfx);
        // Files only the alpha patch has would otherwise outlive the switch back to stable.
        if (undoAlpha)
            removeAlphaFiles(state.optString("alpha_version"), files("stable", stable.optString("version")));
        String url = stable.getString("download_url");
        File archive = new File(Paths.downloads(ctx), fileName(url));
        int mid = from + (to - from) * 7 / 10;
        step(from, mid, "Downloading %s", stable.optString("name", "KeeperFX"));
        Net.download(url, archive, stable.optLong("size_in_bytes", -1), (done, total) -> {
            emit(total > 0 ? (double) done / total : 0, mb(done) + " / " + (total > 0 ? mb(total) : "?"));
            return !cancelled;
        });
        step(mid, to, "Installing %s", stable.optString("name", "KeeperFX"));
        extract7z(archive, kfx, null);
        state = State.load(ctx);
        state.put("kfx_version", stable.optString("version")).put("alpha_version", "").put("alpha_title", "")
                .put("alpha_run_id", "").put("alpha_date", "").put("alpha_commit", "");
        State.save(ctx, state);
        discard(archive);
    }

    /** The latest alpha patch on top of the installed stable release, when it is newer. */
    void applyAlpha(int from, int to) throws Exception {
        applyAlphaBuild(api.alpha(), from, to, false);
    }

    /**
     * One alpha patch (latest from the API, or any from KfxSource.alphas) on top of the stable release.
     * Alpha patches always carry the same full file set, so applying an older one over a newer one is exact.
     */
    void applyAlphaBuild(JSONObject alpha, int from, int to, boolean force) throws Exception {
        JSONObject state = State.load(ctx);
        String version = alpha.optString("version");
        if (version.equals(state.optString("alpha_version")) && !force)
            return;
        String kfxVersion = state.optString("kfx_version");
        if (!kfxVersion.isEmpty() && !"folder".equals(kfxVersion) && !version.startsWith(majorMinor(kfxVersion)))
            AppLog.w("alpha " + version + " over stable " + kfxVersion);
        File kfx = Paths.kfx(ctx);
        if (settings.bool("backup_saves"))
            backupSaves(kfx);
        String url = alpha.getString("download_url");
        File archive = new File(Paths.downloads(ctx), alpha.optString("filename", fileName(url)));
        int mid = from + (to - from) * 2 / 3;
        step(from, mid, "Downloading alpha patch %s", version);
        Net.download(url, archive, alpha.optLong("size_in_bytes", -1), (done, total) -> {
            emit(total > 0 ? (double) done / total : 0, mb(done) + " / " + (total > 0 ? mb(total) : "?"));
            return !cancelled;
        });
        step(mid, to, "Applying alpha patch %s", version);
        extract7z(archive, kfx, null);
        state = State.load(ctx);
        state.put("alpha_version", version).put("alpha_title", alpha.optString("workflow_title", alpha.optString("title")))
                .put("alpha_run_id", alpha.optString("workflow_run_id")).put("alpha_date", alpha.optString("timestamp", alpha.optString("date")))
                .put("alpha_commit", "");
        State.save(ctx, state);
        discard(archive);
    }

    /** The files a KeeperFX release consists of (keeperfx.net's per-release file list), without the leading slash. */
    java.util.Set<String> files(String type, String version) throws IOException {
        java.util.Set<String> out = new java.util.HashSet<>();
        if (version == null || version.isEmpty())
            return out;
        JSONObject files = api.json("release/" + type + "/" + version + "/files").optJSONObject("files");
        if (files == null)
            throw new IOException("keeperfx.net has no file list for " + type + " " + version);
        for (java.util.Iterator<String> it = files.keys(); it.hasNext(); )
            out.add(it.next().replaceFirst("^/+", ""));
        return out;
    }

    /** Deletes the installed alpha's files that {@code keep} does not have (never saves or settings). */
    private void removeAlphaFiles(String alphaVersion, java.util.Set<String> keep) throws IOException {
        if (alphaVersion == null || alphaVersion.isEmpty())
            return;
        File kfx = Paths.kfx(ctx);
        String base = kfx.getCanonicalPath() + File.separator;
        int removed = 0;
        for (String name : files("alpha", alphaVersion)) {
            String n = name.toLowerCase(Locale.ROOT);
            if (keep.contains(name) || n.equals("keeperfx.cfg") || n.startsWith("save/") || n.startsWith("replays/")
                    || n.startsWith("scrshots/") || n.equals("mods/_load_order.cfg"))
                continue;
            File f = new File(kfx, name);
            if (f.getCanonicalPath().startsWith(base) && f.isFile() && f.delete())
                removed++;
        }
        AppLog.i("removed " + removed + " files of alpha " + alphaVersion);
    }

    /**
     * Version task: switch the game data to the stable release ({@code alphaVersion} null) or any alpha
     * patch, newer or older. The engine is not rebuilt here; the launcher then asks for "Rebuild game".
     */
    void switchVersion(String alphaVersion) throws Exception {
        task = "version";
        JSONObject state = State.load(ctx);
        if (state.optBoolean("kfx_from_folder"))
            throw new IOException("Changing the version needs KeeperFX installed by the launcher, not an imported KeeperFX folder.");
        if (!new File(Paths.kfx(ctx), "fxdata").isDirectory())
            throw new IOException("Prepare the game first.");
        File kfx = Paths.kfx(ctx);
        String current = state.optString("alpha_version");
        step(0, 8, "Checking the installed files");
        JSONObject target = null;
        if (alphaVersion != null) {
            org.json.JSONArray list = KfxSource.alphas(ctx);
            for (int i = 0; i < list.length() && target == null; i++)
                if (alphaVersion.equals(list.getJSONObject(i).optString("version")))
                    target = list.getJSONObject(i);
            if (target == null)
                throw new IOException("keeperfx.net no longer offers alpha " + alphaVersion);
        }
        if (settings.bool("backup_saves"))
            backupSaves(kfx);
        java.util.Set<String> stableFiles = files("stable", state.optString("kfx_version"));
        java.util.Set<String> targetFiles = target == null ? new java.util.HashSet<>() : files("alpha", alphaVersion);
        java.util.Set<String> keep = new java.util.HashSet<>(stableFiles);
        keep.addAll(targetFiles);
        removeAlphaFiles(current, keep);
        // Files the current alpha overwrote and the target does not bring back need the stable release.
        boolean needStable = false;
        if (!current.isEmpty())
            for (String f : files("alpha", current))
                if (stableFiles.contains(f) && !targetFiles.contains(f)) {
                    needStable = true;
                    break;
                }
        if (needStable)
            installStable(8, 70, true);
        if (target != null)
            applyAlphaBuild(target, 70, 92, true);
        else {
            state = State.load(ctx);
            state.put("alpha_version", "").put("alpha_title", "").put("alpha_run_id", "").put("alpha_date", "").put("alpha_commit", "");
            State.save(ctx, state);
        }
        applyEndless(92, 93); // the KeeperFX files just installed overwrote some of Endless Keeper's
        step(93, 94, "Adding the original game files");
        copyDkSubset(Paths.dk(ctx), kfx);
        step(94, 100, "Writing settings");
        fromTemplates(kfx);
        ConfigWriter.write(kfx, settings);
        syncClassic(ctx);
        // A version picked by hand is kept until the player updates again.
        State.put(ctx, "pinned", true);
        finish("Version installed");
    }

    /** Update task: newest alpha (or stable) without re-importing. */
    void update() throws Exception {
        task = "update";
        if (!new File(Paths.kfx(ctx), "fxdata").isDirectory())
            throw new IOException("Prepare the game first.");
        State.put(ctx, "pinned", false); // updating means following the newest version again
        State.put(ctx, "kfx_from_folder", false); // Endless Keeper: the stable release, also over an imported folder
        installStable(0, 60);
        copyDkSubset(Paths.dk(ctx), Paths.kfx(ctx));
        if ("ALPHA".equals(settings.get("release_channel")))
            applyAlpha(60, 85);
        applyEndless(85, 93);
        if (settings.bool("official_set_pieces")) {
            try {
                AppLog.i("Set pieces: " + applySetPieces(93, 95));
            } catch (Cancelled c) {
                throw c;
            } catch (Exception e) {
                AppLog.w("Set pieces not updated: " + e); // the update itself is done
            }
        }
        step(95, 100, "Writing settings");
        fromTemplates(Paths.kfx(ctx));
        ConfigWriter.write(Paths.kfx(ctx), settings);
        syncClassic(ctx);
        finish("Up to date");
    }

    // ---- Endless Keeper's own files ----

    static final String ENDLESS_RELEASES = "https://github.com/K11MCH1/Endless-Keeper/releases/download/";

    /** This app's version name, e.g. "1.4.0-11.2 Alpha" (empty when unreadable). */
    static String appVersion(Context c) {
        try {
            String v = c.getPackageManager().getPackageInfo(c.getPackageName(), 0).versionName;
            return v == null ? "" : v;
        } catch (Exception e) {
            return "";
        }
    }

    /**
     * This app's Endless Keeper release patch as {tag, file}: "1.4.0-11.2 Alpha" is v1.4.0-11.2-alpha /
     * endless-keeper-1_4_0-11.2-Alpha-patch.zip (the .7z until 1.4.0-15). Null for a build that is no release (a dev build).
     */
    static String[] endlessPatch(Context c) {
        JSONObject state = State.load(c);
        String version = EndlessBranches.selected(c, state);
        java.util.regex.Matcher m = java.util.regex.Pattern
                .compile("^(\\d+)\\.(\\d+)\\.(\\d+)-(\\d+(?:\\.\\d+)?) ([A-Za-z]+)$").matcher(version);
        if (!m.matches())
            return null;
        String base = m.group(1) + "." + m.group(2) + "." + m.group(3);
        String tag = "v" + base + "-" + m.group(4) + "-" + m.group(5).toLowerCase(Locale.ROOT);
        if (m.group(5).equals("Alpha") && m.group(4).startsWith("41.")) tag = "alpha-builds";
        return new String[]{state.optString("branch_tag", tag),
                "endless-keeper-" + base.replace('.', '_') + "-" + m.group(4) + "-" + m.group(5) + "-patch.zip"};
    }

    /** What the installed Endless Keeper files were put in for: this app's version over this KeeperFX data. */
    static String endlessSignature(Context c, JSONObject state) {
        return EndlessBranches.selected(c, state) + "|" + state.optString("kfx_version") + "|" + state.optString("alpha_version");
    }

    /** True when the game folder has this app version's Endless Keeper files (or the app is a dev build). */
    static boolean endlessCurrent(Context c) {
        if (endlessPatch(c) == null)
            return true;
        File kfx = Paths.kfx(c);
        JSONObject state = State.load(c);
        return !state.optBoolean("branch_incomplete") && endlessSignature(c, state).equals(state.optString("endless_files"))
                && new File(kfx, "levels/endless.cfg").isFile() && new File(kfx, "levels/endless/map00001.lif").isFile();
    }

    /**
     * Endless Keeper's own files (Endless Mode's map pack levels/endless*, its configs, mods and Lua) from the
     * release patch of this app's version, over the KeeperFX data. KeeperFX's downloads have none of them:
     * without them New Run said "the map pack has no level". Again after every KeeperFX install, which
     * overwrites some of them.
     */
    void applyEndless(int from, int to) throws Exception {
        if (endlessCurrent(ctx))
            return;
        String[] patch = endlessPatch(ctx);
        File kfx = Paths.kfx(ctx);
        boolean have = new File(kfx, "levels/endless.cfg").isFile();
        File archive = new File(Paths.downloads(ctx), patch[1]);
        int mid = from + (to - from) * 2 / 3;
        step(from, mid, "Downloading Endless Keeper %s files", EndlessBranches.selected(ctx, State.load(ctx)));
        try {
            Net.download(ENDLESS_RELEASES + patch[0] + "/" + patch[1], archive, -1, (done, total) -> {
                emit(total > 0 ? (double) done / total : 0, mb(done) + " / " + (total > 0 ? mb(total) : "?"));
                return !cancelled;
            });
        } catch (IOException e) {
            check();
            if (have) {
                AppLog.w("Endless Keeper files not updated, keeping the installed ones: " + e);
                return;
            }
            throw new IOException("Cannot download Endless Keeper's files (" + patch[1] + "): " + e.getMessage()
                    + ". Endless Mode needs them: check the connection and tap Update.");
        }
        step(mid, to, "Installing Endless Keeper %s files", EndlessBranches.selected(ctx, State.load(ctx)));
        dropAlpha();
        extractZip(archive, kfx);
        State.put(ctx, "endless_files", endlessSignature(ctx, State.load(ctx)));
        State.put(ctx, "branch_incomplete", false);
        AppLog.i("Endless Keeper files installed: " + patch[1]);
        discard(archive);
    }

    /** Endless task: this app version's Endless Keeper files after an app update (started by the launcher). */
    void endless() throws Exception {
        task = "endless";
        File kfx = Paths.kfx(ctx);
        if (!new File(kfx, "fxdata").isDirectory())
            throw new IOException("Prepare the game first.");
        applyEndless(0, 95);
        step(95, 100, "Writing settings");
        fromTemplates(kfx);
        ConfigWriter.write(kfx, settings);
        syncClassic(ctx);
        finish("Ready");
    }

    private File branchFile(JSONObject build, String kind, int from, int to) throws Exception {
        String name = build.getString(kind);
        File f = new File(Paths.downloads(ctx), name);
        step(from, to, "Downloading %s", name);
        String expected = build.getString(kind + "Hash");
        if (!f.isFile() || !expected.equals("sha256:" + sha256(f))) {
            if (f.exists() && !f.delete()) throw new IOException("Cannot replace " + name);
            Net.download(ENDLESS_RELEASES + build.getString("tag") + "/" + name, f, -1, (done, total) -> {
                emit(total > 0 ? (double)done/total : 0, mb(done));
                return !cancelled;
            });
        }
        check();
        if (!expected.equals("sha256:" + sha256(f))) throw new IOException("Download did not verify. Retry " + name);
        return f;
    }

    void switchBranch(String choice) throws Exception {
        task = "branch";
        JSONObject state = State.load(ctx);
        String bundled = appVersion(ctx);
        boolean local = "local".equals(choice), builtin = "builtin".equals(choice);
        String version = (local || builtin) ? bundled : choice;
        JSONObject engine = null, build = null;
        if (local && EndlessBranches.local(state) == null) throw new IOException("Local engine missing.");
        if ((!local && !builtin) || !version.equals(EndlessBranches.selected(ctx, state)) || !endlessCurrent(ctx)) {
            step(0,5,"Checking Android builds");
            build = EndlessBranches.lookup(version);
            if (!local && !builtin) {
                File apk = branchFile(build, "apk", 5, 43);
                File lib = EndlessBranches.engine(ctx, apk, version);
                discard(apk);
                engine = new JSONObject().put("lib",lib.getAbsolutePath()).put("label",build.getString("label"))
                        .put("source","branch").put("for",dataVersion(state));
            }
            File patch = branchFile(build, "patch", 43, 79);
            step(79,98,"Installing %s", version);
            // Mark data incomplete first. A cancelled extraction must be repaired before Play.
            State.put(ctx,"branch_incomplete",true);
            extractZip(patch, Paths.kfx(ctx));
            fromTemplates(Paths.kfx(ctx));
            ConfigWriter.write(Paths.kfx(ctx), settings);
            syncClassic(ctx);
            discard(patch);
        }
        state = State.load(ctx);
        state.remove("branch_incomplete");
        state.remove("branch_engine");
        state.remove("endless_build");
        state.remove("branch_tag");
        state.put("use_bundled", builtin);
        if (engine != null) state.put("endless_build",version).put("branch_engine",engine).put("branch_tag",build.getString("tag"));
        state.put("endless_files",endlessSignature(ctx,state));
        State.save(ctx,state);
        finish("Ready");
    }

    // ---- the creator's set pieces (2026-11-25) ----

    static final String ENDLESS_API = "https://api.github.com/repos/K11MCH1/Endless-Keeper/releases?per_page=30";

    /** The newest release's set pieces zip as {url, digest ("sha256:..."), release name}; null when none has them. */
    static String[] setPiecesAsset() throws Exception {
        JSONArray rels = new JSONArray(Net.getString(ENDLESS_API));
        for (int i = 0; i < rels.length(); i++) {
            JSONObject r = rels.getJSONObject(i);
            if (r.optBoolean("draft"))
                continue;
            JSONArray as = r.optJSONArray("assets");
            for (int k = 0; as != null && k < as.length(); k++) {
                JSONObject a = as.getJSONObject(k);
                String n = a.optString("name");
                if (n.startsWith("endless-keeper-setpieces") && n.endsWith(".zip"))
                    return new String[]{a.optString("browser_download_url"), a.optString("digest"),
                            r.optString("name", r.optString("tag_name"))};
            }
        }
        return null;
    }

    static String sha256(File f) throws Exception {
        java.security.MessageDigest md = java.security.MessageDigest.getInstance("SHA-256");
        try (InputStream in = new FileInputStream(f)) {
            byte[] buf = new byte[1 << 16];
            for (int n; (n = in.read(buf)) > 0; )
                md.update(buf, 0, n);
        }
        StringBuilder sb = new StringBuilder();
        for (byte b : md.digest())
            sb.append(String.format(Locale.ROOT, "%02x", b));
        return sb.toString();
    }

    static int countPieces(File dir) {
        int n = 0;
        File[] list = dir.listFiles();
        for (int i = 0; list != null && i < list.length; i++)
            if (list[i].isDirectory() && new File(list[i], "setpiece.cfg").isFile())
                n++;
        return n;
    }

    /**
     * The creator's set pieces into levels/endless_cfgs/setpieces/official (replaced as a whole; the player's own
     * pieces beside it are never touched), unless the copy there is the newest release's already: GitHub's checksum
     * of the zip is kept in official/release.sha256. Returns what to tell the player.
     */
    String applySetPieces(int from, int to) throws Exception {
        File kfx = Paths.kfx(ctx);
        File official = new File(kfx, "levels/endless_cfgs/setpieces/official");
        File stamp = new File(official, "release.sha256");
        step(from, from, "Looking for the creator's set pieces");
        String[] asset = setPiecesAsset();
        if (asset == null)
            return "No release has set pieces yet.";
        if (!asset[1].isEmpty() && stamp.isFile()
                && asset[1].equalsIgnoreCase(new String(Files.readAllBytes(stamp.toPath()), "UTF-8").trim()))
            return "You have the latest set-pieces already.";
        File archive = new File(Paths.downloads(ctx), "endless-keeper-setpieces.zip");
        int mid = from + (to - from) * 2 / 3;
        step(from, mid, "Downloading the set pieces of %s", asset[2]);
        Net.download(asset[0], archive, -1, (done, total) -> {
            emit(total > 0 ? (double) done / total : 0, mb(done) + " / " + (total > 0 ? mb(total) : "?"));
            return !cancelled;
        });
        if (asset[1].startsWith("sha256:") && !asset[1].substring(7).equalsIgnoreCase(sha256(archive))) {
            discard(archive);
            throw new IOException("The set pieces download is damaged (its checksum is wrong).");
        }
        step(mid, to, "Installing the set pieces");
        File fresh = new File(official.getParentFile(), "official.new");
        deleteTree(fresh);
        try (ZipFile zip = new ZipFile(archive)) {
            List<String> names = new ArrayList<>();
            for (Enumeration<? extends ZipEntry> e = zip.entries(); e.hasMoreElements(); ) {
                ZipEntry z = e.nextElement();
                if (!z.isDirectory())
                    names.add(z.getName().replace('\\', '/'));
            }
            String strip = commonPrefix(names);
            if (!strip.isEmpty() && names.contains(strip + "setpiece.cfg"))
                strip = ""; /* the zip's one top folder is itself a piece */
            for (Enumeration<? extends ZipEntry> e = zip.entries(); e.hasMoreElements(); ) {
                ZipEntry z = e.nextElement();
                check();
                if (z.isDirectory())
                    continue;
                String rel = z.getName().replace('\\', '/').substring(strip.length());
                if (!safeRelative(rel))
                    continue;
                File out = new File(fresh, rel);
                out.getParentFile().mkdirs();
                try (InputStream in = zip.getInputStream(z)) {
                    Files.copy(in, out.toPath(), StandardCopyOption.REPLACE_EXISTING);
                }
            }
        }
        int n = countPieces(fresh);
        if (n <= 0) {
            deleteTree(fresh);
            throw new IOException("The set pieces download holds no set pieces.");
        }
        deleteTree(official);
        if (!fresh.renameTo(official))
            throw new IOException("The set pieces could not be put in place.");
        try (OutputStream o = new FileOutputStream(stamp)) {
            o.write(asset[1].getBytes("UTF-8"));
        }
        discard(archive);
        return "The set pieces of " + asset[2] + " are installed (" + n + ").";
    }

    /** Set pieces task (Settings, Download beside the option). */
    void setPieces() throws Exception {
        task = "setpieces";
        if (!new File(Paths.kfx(ctx), "fxdata").isDirectory())
            throw new IOException("Prepare the game first.");
        String result = applySetPieces(0, 98);
        step(98, 100, "Writing settings");
        ConfigWriter.write(Paths.kfx(ctx), settings);
        finish(result);
    }

    // ---- Workshop ----

    void installWorkshop(String id, String name, String url, String filename, long size) throws Exception {
        task = "workshop";
        File kfx = Paths.kfx(ctx);
        if (!new File(kfx, "fxdata").isDirectory())
            throw new IOException("Prepare KeeperFX before installing workshop items.");
        File archive = new File(Paths.downloads(ctx), "workshop-" + id + "-" + safeName(filename));
        step(0, 70, "Downloading %s", name);
        Net.download(url, archive, size, (done, total) -> {
            emit(total > 0 ? (double) done / total : 0, mb(done) + " / " + (total > 0 ? mb(total) : "?"));
            return !cancelled;
        });
        step(70, 100, "Installing %s", name);
        List<String> names = new ArrayList<>();
        String lower = filename.toLowerCase(Locale.ROOT);
        if (lower.endsWith(".zip")) {
            try (ZipFile zip = new ZipFile(archive)) {
                for (Enumeration<? extends ZipEntry> e = zip.entries(); e.hasMoreElements(); ) {
                    ZipEntry z = e.nextElement();
                    if (!z.isDirectory())
                        names.add(z.getName().replace('\\', '/'));
                }
                String strip = commonPrefix(names);
                int i = 0;
                for (Enumeration<? extends ZipEntry> e = zip.entries(); e.hasMoreElements(); ) {
                    ZipEntry z = e.nextElement();
                    check();
                    if (z.isDirectory())
                        continue;
                    String rel = z.getName().replace('\\', '/').substring(strip.length());
                    if (!safeRelative(rel) || skipBinary(rel))
                        continue;
                    File out = new File(kfx, rel);
                    out.getParentFile().mkdirs();
                    try (InputStream in = zip.getInputStream(z)) {
                        Files.copy(in, out.toPath(), StandardCopyOption.REPLACE_EXISTING);
                    }
                    emit((double) ++i / names.size(), rel);
                }
            }
        } else if (lower.endsWith(".7z")) {
            String err = SevenZip.extract(archive.getPath(), kfx.getPath(), new SevenZip.Callback() {
                @Override
                public String map(String path, long s) {
                    names.add(path);
                    return null; // listing pass
                }

                @Override
                public boolean progress(long done, long total) {
                    return !cancelled;
                }
            });
            if (err != null)
                throw new IOException(err);
            String strip = commonPrefix(names);
            extract7z(archive, kfx, strip);
        } else {
            throw new IOException("Unsupported workshop file " + filename + "; open it on keeperfx.net instead.");
        }
        JSONObject state = State.load(ctx);
        JSONObject ws = state.optJSONObject("workshop");
        if (ws == null)
            ws = new JSONObject();
        ws.put(id, new JSONObject().put("name", name).put("file", filename).put("installed_at", now()));
        state.put("workshop", ws);
        State.save(ctx, state);
        discard(archive);
        finish("Installed %s", name);
    }

    /**
     * Workshop archives often wrap everything in one folder named after the map;
     * strip it unless it is already a KeeperFX folder (levels, campgns, ...).
     */
    static String commonPrefix(List<String> names) {
        if (names.isEmpty())
            return "";
        String first = names.get(0);
        int slash = first.indexOf('/');
        if (slash <= 0)
            return "";
        String prefix = first.substring(0, slash + 1);
        for (String n : names)
            if (!n.startsWith(prefix))
                return "";
        String top = prefix.substring(0, prefix.length() - 1).toLowerCase(Locale.ROOT);
        for (String known : new String[]{"levels", "campgns", "creatrs", "fxdata", "data", "ldata", "sound", "music", "mods", "save"})
            if (top.equals(known))
                return "";
        return prefix;
    }

    // ---- helpers ----

    /**
     * Endless Keeper (2026-11-22): a KeeperFX alpha patch installed by an older version of this app (its default
     * channel was Alpha) goes: its files that the stable release doesn't have are deleted (when the lists can be
     * read; Endless Keeper's files are put in right after), and the data counts as the stable release again.
     */
    private void dropAlpha() {
        JSONObject state = State.load(ctx);
        String alpha = state.optString("alpha_version");
        if (alpha.isEmpty())
            return;
        try {
            removeAlphaFiles(alpha, files("stable", api.stable().optString("version")));
        } catch (Exception e) {
            AppLog.w("alpha " + alpha + "'s own files stay (lists not readable): " + e);
        }
        try {
            state = State.load(ctx);
            state.put("alpha_version", "").put("alpha_title", "").put("alpha_run_id", "").put("alpha_date", "")
                    .put("alpha_commit", "");
            State.save(ctx, state);
        } catch (Exception e) {
            AppLog.w("alpha state not cleared: " + e);
        }
    }

    /** A release patch .zip over {@code dest}, as extract7z does: no binaries, symbol maps or keeperfx.cfg. */
    private void extractZip(File archive, File dest) throws IOException {
        dest.mkdirs();
        try (ZipFile zip = new ZipFile(archive)) {
            int total = zip.size(), i = 0;
            for (Enumeration<? extends ZipEntry> e = zip.entries(); e.hasMoreElements(); ) {
                ZipEntry z = e.nextElement();
                check();
                i++;
                if (z.isDirectory())
                    continue;
                String rel = z.getName().replace('\\', '/');
                if (!safeRelative(rel) || skipBinary(rel) || rel.equalsIgnoreCase("keeperfx.cfg"))
                    continue;
                File out = new File(dest, rel);
                out.getParentFile().mkdirs();
                try (InputStream in = zip.getInputStream(z)) {
                    Files.copy(in, out.toPath(), StandardCopyOption.REPLACE_EXISTING);
                }
                emit(total > 0 ? (double) i / total : 0, rel);
            }
        } catch (java.util.zip.ZipException e) {
            archive.delete();
            throw new IOException(archive.getName() + " is not a readable zip archive; it will be downloaded again.");
        }
    }

    private void extract7z(File archive, File dest, String stripPrefix) throws IOException {
        long block = SevenZip.largestBlock(archive.getPath());
        ActivityManager am = (ActivityManager) ctx.getSystemService(Context.ACTIVITY_SERVICE);
        ActivityManager.MemoryInfo mi = new ActivityManager.MemoryInfo();
        am.getMemoryInfo(mi);
        AppLog.i(archive.getName() + ": largest block " + mb(block) + ", available " + mb(mi.availMem));
        if (block < 0)
            throw new IOException(archive.getName() + " is not a readable 7z archive; it will be downloaded again.");
        if (block > mi.availMem * 0.7)
            throw new IOException(archive.getName() + " needs " + mb(block) + " of memory to unpack, more than is free ("
                    + mb(mi.availMem) + "). Close other apps and retry, or import a KeeperFX folder copied from a PC.");
        dest.mkdirs();
        String err = SevenZip.extract(archive.getPath(), dest.getPath(), new SevenZip.Callback() {
            @Override
            public String map(String path, long size) {
                String rel = path;
                if (stripPrefix != null && !stripPrefix.isEmpty()) {
                    if (!rel.startsWith(stripPrefix))
                        return null;
                    rel = rel.substring(stripPrefix.length());
                }
                if (!safeRelative(rel) || skipBinary(rel) || rel.equalsIgnoreCase("keeperfx.cfg"))
                    return null;
                return rel;
            }

            @Override
            public boolean progress(long done, long total) {
                emit(total > 0 ? (double) done / total : 0, mb(done) + " / " + mb(total));
                return !cancelled;
            }
        });
        if (err != null) {
            if ("cancelled".equals(err))
                throw new Cancelled();
            if (err.contains("corrupt") || err.contains("truncated") || err.contains("not a 7z"))
                archive.delete();
            throw new IOException(archive.getName() + ": " + err);
        }
    }

    static boolean skipBinary(String rel) {
        String n = rel.toLowerCase(Locale.ROOT);
        String base = n.substring(n.lastIndexOf('/') + 1);
        return n.endsWith(".exe") || n.endsWith(".dll") || n.endsWith(".map") || n.endsWith(".pdb")
                || base.startsWith("keeperfx-launcher") || base.startsWith("unins") || base.equals("launch.sh");
    }

    static boolean safeRelative(String rel) {
        if (rel.isEmpty() || rel.startsWith("/") || rel.contains("\\") || rel.contains(":"))
            return false;
        for (String part : rel.split("/"))
            if (part.equals(".."))
                return false;
        return true;
    }

    /** The 20 DK files KeeperFX needs, from a DK copy into a game root (both lowercase). */
    private void copyDkSubset(File from, File to) throws IOException {
        int missing = 0;
        for (String f : DK_DATA)
            missing += copyIfPresent(new File(from, "data/" + f), new File(to, "data/" + f)) ? 0 : 1;
        for (String f : DK_SOUND)
            missing += copyIfPresent(new File(from, "sound/" + f), new File(to, "sound/" + f)) ? 0 : 1;
        for (String f : DK_MUSIC) {
            File src = new File(from, "music/" + f);
            if (!src.isFile())
                src = new File(from, f);
            copyIfPresent(src, new File(to, "music/" + f)); // music is optional
        }
        if (missing > 0 && !new File(to, "data/bluepal.dat").isFile())
            throw new IOException(missing + " required Dungeon Keeper files are missing (data/*.dat, sound/*.sbk).");
    }

    private static boolean copyIfPresent(File src, File dst) throws IOException {
        if (dst.isFile() && src.isFile() && dst.length() == src.length())
            return true;
        if (!src.isFile())
            return dst.isFile();
        dst.getParentFile().mkdirs();
        Files.copy(src.toPath(), dst.toPath(), StandardCopyOption.REPLACE_EXISTING);
        return true;
    }

    /**
     * An inactive mods/load_order.cfg so the engine does not warn about a missing
     * file. KeeperFX's _load_order.cfg template enables two demo mods, so it is never
     * copied; an existing file the player made is left alone.
     */
    static void fromTemplates(File kfx) throws IOException {
        File mods = new File(kfx, "mods");
        File order = new File(mods, "load_order.cfg");
        if (!mods.isDirectory())
            return;
        if (order.isFile()) {
            // Keep it unless it is the demo template verbatim, which launcher 0.1.0 dev
            // builds wrote by mistake (it enables tunneller_imp_swap and instant_charge_up).
            File template = new File(mods, "_load_order.cfg");
            if (!template.isFile() || !java.util.Arrays.equals(Files.readAllBytes(order.toPath()), Files.readAllBytes(template.toPath())))
                return;
        }
        String nl = "\r\n";
        String quiet = "; KeeperFX mods load order, created empty by the Keeper Recomped launcher." + nl
                + "; Add a mod's folder name under a section to enable it; see _load_order.cfg for an example." + nl + nl
                + "[after_base]" + nl + nl + "[after_campaign]" + nl + nl + "[after_map]" + nl;
        Files.write(order.toPath(), quiet.getBytes(java.nio.charset.StandardCharsets.UTF_8));
    }

    /** The Play Original root, relinked when the KeeperFX tree changed since the last sync. */
    static synchronized File syncClassic(Context c) throws IOException {
        File kfx = Paths.kfx(c), original = Paths.original(c);
        JSONObject st = State.load(c);
        JSONObject ws = st.optJSONObject("workshop");
        String sig = ClassicRoot.signature(kfx, st.optString("kfx_version") + "|" + st.optString("alpha_version")
                + "|" + (ws == null ? 0 : ws.length()) + "|" + st.optString("prepared_at"));
        if (!ClassicRoot.current(original, sig)) {
            long t = System.currentTimeMillis();
            ClassicRoot.sync(kfx, original, sig);
            AppLog.i("classic root linked in " + (System.currentTimeMillis() - t) + " ms");
        }
        return original;
    }

    private void backupSaves(File kfx) throws IOException {
        File save = new File(kfx, "save");
        String[] list = save.list();
        if (list == null || list.length == 0)
            return;
        File backup = new File(ctx.getFilesDir(), "save-backup/" + new SimpleDateFormat("yyyyMMdd-HHmmss", Locale.ROOT).format(new Date()));
        backup.mkdirs();
        for (String name : list) {
            File f = new File(save, name);
            if (f.isFile())
                try (InputStream in = new FileInputStream(f); OutputStream out = new FileOutputStream(new File(backup, name))) {
                    byte[] buf = new byte[65536];
                    int n;
                    while ((n = in.read(buf)) > 0)
                        out.write(buf, 0, n);
                }
        }
    }

    /** Downloaded KeeperFX archives (stable release, alpha patches) go unless the player keeps them. */
    private void discard(File archive) {
        if (!settings.bool("keep_downloads"))
            archive.delete();
    }

    private static String majorMinor(String version) {
        String[] p = version.split("\\.");
        return p.length >= 2 ? p[0] + "." + p[1] : version;
    }

    static String fileName(String url) {
        String s = url.substring(url.lastIndexOf('/') + 1);
        int q = s.indexOf('?');
        return safeName(q >= 0 ? s.substring(0, q) : s);
    }

    static String safeName(String s) {
        String n = s.replaceAll("[^A-Za-z0-9._-]", "_");
        return n.isEmpty() ? "download" : n;
    }

    static String now() {
        return new SimpleDateFormat("yyyy-MM-dd'T'HH:mm:ssZ", Locale.ROOT).format(new Date());
    }
}

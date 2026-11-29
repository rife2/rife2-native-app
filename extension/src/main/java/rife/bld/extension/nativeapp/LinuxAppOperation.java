/*
 * Copyright 2026 Geert Bevin (gbevin[remove] at uwyn dot com)
 * Licensed under the Apache License, Version 2.0 (the "License")
 */
package rife.bld.extension.nativeapp;

import rife.bld.WebProject;
import rife.bld.extension.NativeAppProject;
import rife.bld.operations.AbstractOperation;
import rife.tools.FileUtils;

import java.io.File;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;

/**
 * Puts a Linux app together around the site's native library for Linux,
 * which {@code app-library linux} built: a program that shows the site in a
 * GTK 4 window with WebKitGTK, compiled against the library, with the file
 * beside it that says which app it is, its desktop entry and its icon. On a
 * Mac it's compiled in the Linux container that built the library. It runs
 * where GTK 4 and WebKitGTK 6.0 are installed, from its directory, or from
 * a package like a Flatpak that installs the files of that directory. What
 * it's made of is in {@link NativeAppSettings#linuxApp()}.
 *
 * @author Geert Bevin (gbevin[remove] at uwyn dot com)
 * @since 1.11.0
 */
public class LinuxAppOperation extends AbstractOperation<LinuxAppOperation> {
    private WebProject project_;
    private NativeAppSettings settings_;
    private File directory_;

    /**
     * The project whose site this is for, with its settings when it's a
     * {@link NativeAppProject}.
     *
     * @param project the project
     * @return this operation
     * @since 1.11.0
     */
    public LinuxAppOperation fromProject(WebProject project) {
        project_ = project;
        if (project instanceof NativeAppProject app) {
            settings_ = app.nativeApp();
        }
        return this;
    }

    /**
     * What the native library and the app are, for a project that isn't a
     * {@link NativeAppProject}.
     *
     * @param settings the settings
     * @return this operation
     * @since 1.11.0
     */
    public LinuxAppOperation settings(NativeAppSettings settings) {
        settings_ = settings;
        return this;
    }

    /**
     * The settings of the native library and the app.
     *
     * @return the settings; or {@code null} when none were given
     * @since 1.11.0
     */
    public NativeAppSettings settings() {
        return settings_;
    }

    /**
     * Where the app was put together, once it was.
     *
     * @return the directory; or {@code null} before the operation ran
     * @since 1.11.0
     */
    public File directory() {
        return directory_;
    }

    @Override
    public void execute()
    throws Exception {
        if (null == project_) throw new IllegalStateException("fromProject() wasn't given a project");
        if (null == settings_) throw new IllegalStateException("settings() weren't given");
        Platform.require(Target.LINUX);
        var app = settings_.linuxApp();
        var name = new SiteOnJvm(project_, settings_, null, Target.LINUX).libraryName();
        var library = NativeLibraryOperation.directory(project_, settings_, Target.LINUX);
        Linux.requireLibrary(library, name);
        var id = null == app.id() ? project_.pkg() : app.id();
        if (null == id || !id.matches("[A-Za-z_][A-Za-z0-9_-]*(\\.[A-Za-z_][A-Za-z0-9_-]*)+")) {
            throw new IllegalArgumentException("The identifier of the app for Linux is in reverse domain notation, like com.example.myapp, not " + id +
                                               ": nativeApp().linuxApp().id(...)");
        }

        var root = settings_.destinationDirectory(project_);
        var out = new File(root, "linux-app");
        Commands.delete(out);
        out.mkdirs();
        var linux = new Linux(Platform.isMac() ? GraalVm.find() : null, root);
        // what's compiled against is asked first, which is where a Mac without Docker stops
        var packages = linux.packages(out);
        FileUtils.copy(new File(library, "lib" + name + ".so"), new File(out, "lib" + name + ".so"));
        var tools = new File(out, "tools");
        var source = Resources.extract("rife2_native_app_linux.c", out);
        var compile = new ArrayList<>(List.of("gcc", "-O2", "-Wall", "-Wextra", "-Wno-unused-parameter", "-o", new File(out, name).getAbsolutePath(),
            source.getAbsolutePath(), "-I" + library.getAbsolutePath()));
        compile.addAll(packages);
        // the library is found beside the program, wherever the directory is put
        compile.addAll(List.of("-L" + out.getAbsolutePath(), "-l" + name, "-Wl,-rpath,$ORIGIN"));
        linux.run(out, compile);
        Commands.delete(tools);

        var version = null == app.versionName() ? project_.version().toString() : app.versionName();
        var told = new LinkedHashMap<>(settings_.properties());
        FileUtils.writeString(Linux.ini(id, null == app.name() ? project_.name() : app.name(), version, app.build(), app.start(), told), new File(out, name + ".ini"));
        FileUtils.writeString(Linux.desktopEntry(id, null == app.name() ? project_.name() : app.name(), name, app.categories()), new File(out, id + ".desktop"));
        if (app.icon() != null) {
            var icon = app.icon().isAbsolute() ? app.icon() : new File(project_.workDirectory(), app.icon().getPath());
            FileUtils.copy(icon, new File(out, id + ".png"));
        }

        directory_ = out;
        if (app.directory() != null) {
            var elsewhere = app.directory().isAbsolute() ? app.directory() : new File(project_.workDirectory(), app.directory().getPath());
            Commands.delete(elsewhere);
            FileUtils.copyDirectory(out, elsewhere);
            new File(elsewhere, name).setExecutable(true);
            directory_ = elsewhere;
        }
        if (!silent()) {
            System.out.println("Put the Linux app together in " + directory_ + ", started with ./" + name);
        }
    }
}

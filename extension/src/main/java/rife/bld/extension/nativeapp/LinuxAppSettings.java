/*
 * Copyright 2026 Geert Bevin (gbevin[remove] at uwyn dot com)
 * Licensed under the Apache License, Version 2.0 (the "License")
 */
package rife.bld.extension.nativeapp;

import java.io.File;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

/**
 * What {@code app-linux} puts together as a Linux app around the site's
 * native library: a program that shows the site in a GTK 4 window with
 * WebKitGTK, the file beside it that says which app it is, its desktop
 * entry and its icon.
 *
 * @author Geert Bevin (gbevin[remove] at uwyn dot com)
 * @since 1.11.0
 */
public class LinuxAppSettings {
    private String id_;
    private String name_;
    private String versionName_;
    private String build_ = "1";
    private File icon_;
    private String start_ = "/";
    private final List<String> categories_ = new ArrayList<>(List.of("Utility"));
    private File directory_;

    /**
     * The identifier of the app, in reverse domain notation like
     * {@code com.example.myapp}, which names its desktop entry, its icon,
     * its window and the directory where the site keeps what lasts; the
     * package of the project when it's not set.
     *
     * @param id the identifier
     * @return these settings
     * @since 1.11.0
     */
    public LinuxAppSettings id(String id) {
        id_ = id;
        return this;
    }

    /**
     * The identifier of the app.
     *
     * @return the identifier; or {@code null} for the package of the project
     * @since 1.11.0
     */
    public String id() {
        return id_;
    }

    /**
     * The name of the app that people see, in its window and on the
     * desktop; the name of the project when it's not set.
     *
     * @param name the name
     * @return these settings
     * @since 1.11.0
     */
    public LinuxAppSettings name(String name) {
        name_ = name;
        return this;
    }

    /**
     * The name of the app.
     *
     * @return the name; or {@code null} for the name of the project
     * @since 1.11.0
     */
    public String name() {
        return name_;
    }

    /**
     * The version of the app and its build number, which the site is told;
     * the project's version and 1 when it's not set.
     *
     * @param name the version, like {@code 1.2.0}
     * @param build the build number, like {@code 52}
     * @return these settings
     * @since 1.11.0
     */
    public LinuxAppSettings version(String name, String build) {
        versionName_ = name;
        build_ = null == build ? "1" : build;
        return this;
    }

    /**
     * The version of the app.
     *
     * @return the version; or {@code null} for the project's
     * @since 1.11.0
     */
    public String versionName() {
        return versionName_;
    }

    /**
     * The build number of the app.
     *
     * @return the build number
     * @since 1.11.0
     */
    public String build() {
        return build_;
    }

    /**
     * The icon of the app, a square PNG of at least 256 pixels, which is
     * put beside the program under the identifier of the app.
     *
     * @param icon the icon
     * @return these settings
     * @since 1.11.0
     */
    public LinuxAppSettings icon(File icon) {
        icon_ = icon;
        return this;
    }

    /**
     * The icon of the app.
     *
     * @return the icon; or {@code null} when it wasn't set
     * @since 1.11.0
     */
    public File icon() {
        return icon_;
    }

    /**
     * The address of the site that the window opens with; {@code /} when
     * it's not set.
     *
     * @param path the path of the address, which starts with {@code /}
     * @return these settings
     * @since 1.11.0
     */
    public LinuxAppSettings start(String path) {
        if (!path.startsWith("/")) {
            throw new IllegalArgumentException("The address that the app starts with begins with '/': " + path);
        }
        start_ = path;
        return this;
    }

    /**
     * The address that the window opens with.
     *
     * @return the path of the address
     * @since 1.11.0
     */
    public String start() {
        return start_;
    }

    /**
     * The categories of the desktop entry, which a desktop sorts its apps
     * in, like {@code Education} or {@code Office}; {@code Utility} when
     * they're not set.
     *
     * @param categories the categories
     * @return these settings
     * @since 1.11.0
     */
    public LinuxAppSettings categories(String... categories) {
        categories_.clear();
        categories_.addAll(Arrays.asList(categories));
        return this;
    }

    /**
     * The categories of the desktop entry.
     *
     * @return the categories
     * @since 1.11.0
     */
    public List<String> categories() {
        return categories_;
    }

    /**
     * Where the app is copied once it's put together in {@code linux-app}
     * in the directory of the libraries, which replaces what that directory
     * held. A relative directory is one of the project's.
     *
     * @param directory the directory
     * @return these settings
     * @since 1.11.0
     */
    public LinuxAppSettings directory(File directory) {
        directory_ = directory;
        return this;
    }

    /**
     * Where the app is put together, when it was set.
     *
     * @return the directory; or {@code null} when it wasn't set
     * @since 1.11.0
     */
    public File directory() {
        return directory_;
    }
}

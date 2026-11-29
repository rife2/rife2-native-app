/*
 * Copyright 2026 Geert Bevin (gbevin[remove] at uwyn dot com)
 * Licensed under the Apache License, Version 2.0 (the "License")
 */
package rife.bld.extension.nativeapp;

import rife.tools.FileUtils;

import java.io.File;
import java.io.IOException;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.List;

// What building and checking for Linux needs: on Linux the tools of the
// machine, for its processor, on a Mac a Linux container for arm64 with the
// GraalVM that builds for the Mac, which sees the folder of the libraries at
// the same path, so that a path means the same on both sides.
final class Linux {
    // what the app is compiled against, as pkg-config knows them
    static final List<String> PACKAGES = List.of("gtk4", "webkitgtk-6.0", "gio-unix-2.0");

    private final GraalVm graalvm_;
    private final File root_;
    private String image_;

    // the GraalVM is only needed on a Mac, where the container has the same one for Linux
    Linux(GraalVm graalvm, File root) {
        graalvm_ = graalvm;
        root_ = root.getAbsoluteFile();
    }

    File library(SiteOnJvm site, List<File> classpath, File configuration, File out)
    throws Exception {
        var name = site.libraryName();
        if (Platform.isLinux()) {
            Commands.run(out, NativeLibraryOperation.nativeImage(graalvm_.tool("native-image"), List.of(), classpath, configuration, new File(out, "lib" + name)));
        } else {
            // the container sees the folder of the libraries, so it gets copies of what's elsewhere
            var inside = new File(out, "classpath");
            inside.mkdirs();
            var seen = new ArrayList<File>();
            for (var entry : classpath) {
                if (entry.getAbsoluteFile().toPath().startsWith(root_.toPath())) {
                    seen.add(entry);
                    continue;
                }
                var copy = new File(inside, seen.size() + "-" + entry.getName());
                if (entry.isDirectory()) {
                    FileUtils.copyDirectory(entry, copy);
                } else {
                    FileUtils.copy(entry, copy);
                }
                seen.add(copy);
            }
            run(out, NativeLibraryOperation.nativeImage(new File("/opt/graalvm/bin/native-image"), List.of(), seen, configuration, new File(out, "lib" + name)));
            Commands.delete(inside);
        }
        // GraalVM puts the desktop libraries of the JDK beside what it builds, which the site doesn't use
        var others = out.listFiles((directory, file) -> file.startsWith("lib") && file.endsWith(".so") && !file.equals("lib" + name + ".so"));
        if (others != null) {
            for (var file : others) {
                Files.delete(file.toPath());
            }
        }
        return new File(out, "lib" + name + ".so");
    }

    // what the compiler is given to compile and link against the packages
    List<String> packages(File directory)
    throws Exception {
        var command = new ArrayList<>(List.of("pkg-config", "--cflags", "--libs"));
        command.addAll(PACKAGES);
        var flags = output(directory, command).trim();
        return flags.isEmpty() ? List.of() : List.of(flags.split("\\s+"));
    }

    void run(File directory, List<String> command)
    throws Exception {
        Commands.run(directory, Platform.isLinux() ? command : contained(directory, command));
    }

    String output(File directory, List<String> command)
    throws Exception {
        return Commands.output(directory, Platform.isLinux() ? command : contained(directory, command));
    }

    private List<String> contained(File directory, List<String> command)
    throws Exception {
        return inContainer(image(), root_, directory, command);
    }

    static List<String> inContainer(String image, File root, File directory, List<String> command) {
        var mounted = root.getAbsolutePath();
        var contained = new ArrayList<>(List.of("docker", "run", "--rm", "-v", mounted + ":" + mounted, "-w", directory.getAbsolutePath(), image));
        contained.addAll(command);
        return contained;
    }

    private String image()
    throws Exception {
        if (image_ == null) {
            if (graalvm_ == null) {
                throw new IllegalStateException("A build for Linux on a Mac needs its GraalVM");
            }
            var image = "rife2-native-app-linux:" + graalvm_.community().replace('+', '_');
            var docker = Files.createTempDirectory("rife2-native-app-linux").toFile();
            try {
                FileUtils.copy(Resources.extract("Dockerfile.linux", docker), new File(docker, "Dockerfile"));
                System.out.println("Preparing the Linux container that builds for Linux, which downloads GraalVM for Linux the first time");
                try {
                    Commands.output(docker, List.of("docker", "build", "-q", "-t", image, "--build-arg", "GRAALVM=" + graalvm_.community(),
                        "--build-arg", "GRAALVM_SHA256=" + graalvm_.linuxChecksum(), docker.getAbsolutePath()));
                } catch (IOException e) {
                    throw new IOException("The Linux container that a Mac builds for Linux in couldn't be prepared, which needs Docker installed and running: " + e.getMessage(), e);
                }
            } finally {
                Commands.delete(docker);
            }
            image_ = image;
        }
        return image_;
    }

    // the file beside the app's program that says which app it is, see linux/rife2_native_app_linux.c
    static String ini(String id, String name, String version, String build, String start, java.util.Map<String, String> properties) {
        var ini = new StringBuilder("[app]\n");
        ini.append("id=").append(value(id)).append('\n');
        ini.append("name=").append(value(name)).append('\n');
        ini.append("version=").append(value(version)).append('\n');
        ini.append("build=").append(value(build)).append('\n');
        ini.append("start=").append(value(start)).append('\n');
        if (!properties.isEmpty()) {
            ini.append("\n[properties]\n");
            for (var property : properties.entrySet()) {
                ini.append(key(property.getKey())).append('=').append(value(property.getValue())).append('\n');
            }
        }
        return ini.toString();
    }

    // what a Linux desktop shows the app by, from where it's installed
    static String desktopEntry(String id, String name, String program, List<String> categories) {
        var listed = new StringBuilder();
        for (var category : categories) {
            if (category.isEmpty() || category.contains(";")) {
                throw new IllegalArgumentException("A category of the app for Linux is a word, not '" + category + "'");
            }
            listed.append(value(category)).append(';');
        }
        return "[Desktop Entry]\n" +
               "Type=Application\n" +
               "Name=" + value(name) + '\n' +
               "Exec=" + value(program) + '\n' +
               "Icon=" + value(id) + '\n' +
               "StartupWMClass=" + value(id) + '\n' +
               "Terminal=false\n" +
               "Categories=" + listed + '\n';
    }

    // A value of these files ends at the end of its line, and GKeyFile and a
    // desktop read a backslash as an escape and leave out spaces it starts with.
    static String value(String value) {
        if (value.contains("\n") || value.contains("\r")) {
            throw new IllegalArgumentException("A value of the app for Linux is on one line: " + value);
        }
        var escaped = value.replace("\\", "\\\\");
        return escaped.startsWith(" ") ? "\\s" + escaped.substring(1) : escaped;
    }

    // a name of a property is read as it is, up to the =
    static String key(String key) {
        if (key.isEmpty() || !key.equals(key.strip()) || key.startsWith("#") || key.matches(".*[=\\[\\]\\r\\n].*")) {
            throw new IllegalArgumentException("The name of a property can't be told to the app for Linux: '" + key + "'");
        }
        return key;
    }

    static void requireLibrary(File out, String name)
    throws IOException {
        if (!new File(out, "lib" + name + ".so").exists()) {
            throw new IllegalStateException("There's no library for linux in " + out + " yet: app-library linux");
        }
    }
}

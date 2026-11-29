/*
 * Copyright 2026 Geert Bevin (gbevin[remove] at uwyn dot com)
 * Licensed under the Apache License, Version 2.0 (the "License")
 */
package rife.bld.extension.nativeapp;

// the native libraries are built with Xcode's tools and the NDK of a Mac, and the ones for Linux on Linux too
final class Platform {
    private Platform() {
    }

    static boolean isMac() {
        return System.getProperty("os.name", "").toLowerCase().startsWith("mac");
    }

    static boolean isLinux() {
        return System.getProperty("os.name", "").toLowerCase().startsWith("linux");
    }

    static void requireMac() {
        if (!isMac()) {
            throw new IllegalStateException("The native libraries of rife2-native-app are built on a Mac, with Xcode, GraalVM, and for Android the NDK and Docker");
        }
    }

    static void require(Target target) {
        if (target != Target.LINUX) {
            requireMac();
        } else if (!isMac() && !isLinux()) {
            throw new IllegalStateException("The libraries for Linux of rife2-native-app are built on Linux, or on a Mac with Docker");
        }
    }
}

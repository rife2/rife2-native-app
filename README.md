[![License](https://img.shields.io/badge/license-Apache%20License%202.0-blue.svg)](https://opensource.org/licenses/Apache-2.0)
[![Java](https://img.shields.io/badge/java-17%2B-blue)](https://www.oracle.com/java/technologies/javase/jdk17-archive-downloads.html)
[![bld](https://img.shields.io/badge/3.0.1-FA9052?label=bld&labelColor=2392FF)](https://rife2.com/bld)
[![Release](https://img.shields.io/github/release/rife2/rife2-native-app.svg)](https://github.com/rife2/rife2-native-app/releases/latest)
[![Snapshot](https://img.shields.io/maven-metadata/v?metadataUrl=https%3A%2F%2Frepo.rife2.com%2Fsnapshots%2Fcom%2Fuwyn%2Frife2%2Fbld-native-app%2Fmaven-metadata.xml&label=snapshot)](https://repo.rife2.com/#/snapshots/com/uwyn/rife2/bld-native-app)
[![bld-ci](https://github.com/rife2/rife2-native-app/actions/workflows/bld.yml/badge.svg)](https://github.com/rife2/rife2-native-app/actions/workflows/bld.yml)
[![Tests](https://rife2.com/tests-badge/badge/com.uwyn.rife2/bld-native-app)](https://github.com/rife2/rife2-native-app/actions/workflows/bld.yml)

# RIFE2 Native App

Runs a [RIFE2](https://rife2.com) site inside an iOS, macOS, visionOS, Android or Linux app.
GraalVM compiles the site to a native library, and the app's web view gets
its pages from that library in the same process, without a server or a port.

This is what [Gates of Humanity](https://hd.uwyn.com) does, on the
[App Store](https://apps.apple.com/app/id6834835560) and on
[Google Play](https://play.google.com/store/apps/details?id=com.uwyn.gatesofhumanity),
lifted out of it so that another app doesn't have to write it again.

The part that runs inside the site is in RIFE2 itself, in the package
`rife.nativeapp`, so a site needs nothing but the RIFE2 jar. This repository
has what goes around it: the code of the apps, and what builds and checks
the native library.

Everything here runs on a Mac with Apple silicon, and builds for arm64:
iOS and visionOS devices and their simulators on that Mac, macOS, Android
devices and emulators of `arm64-v8a`, and Linux. The Linux app is also built
on Linux itself, for the processor of that machine, which is how it's built
for x86-64.

## What's here

| Part | What it does |
|---|---|
| `Package.swift` and `apple/` | the Swift package `RIFE2NativeApp`, which starts the site's Java in an iOS, macOS or visionOS app and shows its pages in a web view |
| `android/` | the classes that show the site in an Android app, and the bridge that's linked into the site's library |
| `linux/` | the program that shows the site in a Linux app, a GTK 4 window with WebKitGTK |
| `extension/` | the bld extension `bld-native-app`, which builds the site into a native library and checks it |
| `checks/ask.c` | asks a native library for addresses without an app, to compare its answers with the JVM's |
| `checks/android/` | an app made of the Android classes only, which shows a native library and taps through it |
| `checks/script/` | checks RIFE2's script of the pages, the way a web view of Apple and of Android runs it |
| `examples/workorders/` | a field service app whose technician's site runs in the office's browser and offline inside an iPhone app |

## The site

An app names its site in `src/main/resources/META-INF/services/rife.engine.Site`:

```
com.example.MySite
```

The site needs a constructor without arguments. A site that needs what the
app tells it before it exists, like the directory of its database, is made
by a `rife.nativeapp.SiteProvider` instead, which the app names in
`META-INF/services/rife.nativeapp.SiteProvider`:

```java
public class MyApp implements SiteProvider {
    public Site site(HierarchicalProperties properties) {
        // an app extension isn't told a directory for what lasts
        return new MySite(new File(properties.getValueString(NativeApp.DATA_PROPERTY, "build/data")));
    }
}
```

A provider can also put properties of its own into those it's given, which
the site then reads like the others.

These are classes of RIFE2's `rife.nativeapp`. What the app tells the site
arrives as properties, which a site can also read in its `setup()`:

| Property | What it is |
|---|---|
| `rife.nativeapp.platform` | `ios`, `mac`, `vision`, `android` or `linux` |
| `rife.nativeapp.data` | the directory where the app keeps what should last; the cookies of the site are kept there |
| `rife.nativeapp.scheme`, `rife.nativeapp.host` | the address that the web view has the site at: `app://site` on Apple's systems and `https://<package>.invalid` on Android, unless the app says otherwise; an Android app keeps `https` |
| `rife.nativeapp.temp` | the directory for temporary files and uploads, when Java's own isn't one that the app may write in |
| `rife.nativeapp.version`, `rife.nativeapp.buildNumber` | the version of the app and its build number |
| `rife.nativeapp.wholeResponses` | `true` when the app takes each answer all at once on the thread that asked, as on Android; a response that goes on after its request, like an event stream, then ends with it |

The cookies of the site are kept by its cookie jar, apart from the web
view's: a cookie that a page's script sets in `document.cookie` doesn't
reach the site, and one that the site sets can't be read there.

The site runs with `java.awt.headless` set to `true`, unless the app set it
first. It has no display, and a native image on a Mac can only draw
images, like the ones that RIFE2's content management scales, when it's
headless.

The scripts, styles and images of the site are served from the classpath
directory `webapp`, which is where the native build puts all of
`src/main/webapp`. They're only served for an address that no route of the
site takes, so a route that takes every path keeps them, the script of the
pages among them, from being served.

## The pages

A template includes this in its `<head>`, after its viewport `<meta>`:

```html
<!--v context:nativeAppScript/-->
```

In a browser, it's empty. Inside an app, it's the script of RIFE2's
`rife.nativeapp`, which does what a web view doesn't do by itself:
printing, posting [the files of a script](#files-that-a-script-posts) on
Apple's systems, and on Android also sharing, saving a file and handing over
what a page posts. It also:

- adds the classes `in-app` and `on-<platform>` to the `<html>` element,
  for styles of a page in an app or on one platform,
- sets `window.rife2NativeApp.platform`, for a page's own scripts,
- on Apple's systems, replaces the content of the viewport `<meta>` with
  `width=device-width, initial-scale=1, maximum-scale=1, user-scalable=no, viewport-fit=cover`,
  so that a page keeps its size under two fingers and is laid out to the
  edges of the screen, as a screen of an app is, unless the app says that
  its pages zoom, with `zooms` on both platforms.

A page and its app tell each other what's their own through
`window.rife2NativeApp`, the same way on every platform:

```js
if (rife2NativeApp.hears('saved')) {
    rife2NativeApp.tell('saved', {name: 'Ada', born: '1815-12-10'});
}
rife2NativeApp.on('chart', address => showChart(address));
```

`tell(name, data)` tells the app something that a script can send, and
answers whether the app hears it; `hears(name)` says that beforehand. The
app tells the page what `on(name, listener)` hears. The app says what it
hears before the page's own scripts run, with the protocol that it speaks,
which a page reads as `rife2NativeApp.protocol`: 1 has all of this, and an
app of before it hears nothing of a page's own.

### Files that a script posts

A web view of Apple leaves out what a script posts to the app's scheme when
there's a file in it that a script made, like a picture that was made
smaller, and also any file that `fetch` or an `XMLHttpRequest` posts by itself
instead of in a form. The site gets an empty request then. The script of the
pages has these posted as their bytes, so they arrive as in a browser. The
page has the whole file in its memory for that, one that the user chose too.

What it can't do that for is a synchronous `XMLHttpRequest`,
`navigator.sendBeacon`, a worker, and a form that's submitted after a script
put a file in one of its fields. Post that form with `fetch` and a
`FormData` instead. A form with a file that the user chose is fine.

## The C functions

RIFE2's `rife.nativeapp.EntryPoints` has these, which native-image only
exports when it builds a shared library; an executable of a site doesn't
have them.

```c
int rife2_abi(graal_isolatethread_t* thread);
void rife2_property(graal_isolatethread_t* thread, const char* name, const char* value);
void rife2_handle(graal_isolatethread_t* thread, long long id, const char* url, const char* method, const char* headers,
                  const char* body, int length, void* context,
                  void (*committed)(void* context, int status, const char* headers),
                  void (*content)(void* context, const char* bytes, int length),
                  void (*ended)(void* context, int how, const char* failure));
void rife2_cancel(graal_isolatethread_t* thread, long long id);
```

Texts are UTF-8 that ends with a zero, and headers are lines of a name, a
colon and a value. A request tells the status and the headers once, the
content as it's written, and once how it ended: 0 completed, 1 failed with
why, or with `NULL` when there wasn't the memory to say why, 2 cancelled.
A request that the site couldn't handle at all is only told that it
failed. Nothing comes after the end, so that's where the app lets go of
its context. The text of a failure is only the app's during the
call. Each request has a number that no request had before, which
`rife2_cancel` takes; a cancel can come before its request.
`rife2_abi` answers 1 and changes when these signatures do.

## The Swift package

An iOS 17, macOS 14 or visionOS 26 app adds this repository as a Swift
package, with the version of a release or with `branch: "master"` for the
latest state. Its target also adds the framework that native-image built from
its site to "Frameworks, Libraries, and Embedded Content" with "Embed &
Sign": `build/native/mysite.xcframework` for iOS and visionOS, which has the
frameworks for their devices and simulators that were built, so build both
of a system before an archive, or `build/native/mac/mysite.framework` for
macOS. Then a SwiftUI
app shows the site with:

```swift
import RIFE2NativeApp
import SwiftUI

@main
struct MyApp: App {
    @StateObject private var pages = NativePages(start: "/")

    var body: some Scene {
        WindowGroup {
            NativePagesView(pages: pages)
        }
    }
}
```

`NativePages` opens links that leave the site in the system, saves or
shares the files that a page downloads, prints, and loads the page again
when the system stopped what draws it. It publishes the `path` of the page
that's shown and whether it `canGoBack` and `canGoForward`, for what the
app shows around the pages. `NativePages(start:site:background:inspectable:zooms:)`
also takes the color behind the pages, whether Safari's Web Inspector can
look into them, and whether they zoom, which on a Mac they always do. Then:

| Of `NativePages` | What it does |
|---|---|
| `listen(name) { data in }` | hears what a page tells the app with `rife2NativeApp.tell(name, data)`, only from a page of the site; called in `configure(_:)`, so that the first page knows |
| `tell(name, data)` | tells the page that's shown what it hears with `rife2NativeApp.on(name, listener)` |
| `call(function, arguments...) { called, result in }` | calls a function of the page, like `showChart` or `charts.show`, found from `window` on as a `function` or a `var` is, with arguments that are given as they are, never written into a script, and tells whether the page has it and what it returned |
| `press(selector) { pressed in }` | presses what a CSS selector finds on the page, a button for instance |
| `open(url)` | shows an address of the site, one that a widget was tapped for for instance, and answers whether it was one; before the web view is made, that's the first page |
| `go(path)` | shows a path of the site |
| `back()`, `forward()`, `reload()` | as a browser does |
| `whenLoaded { }` | runs once the page that's loading is there, the one that a redirect leads to, or now when none is; not when the page doesn't load |
| `own(url)` | whether an address is one of the site, as `NativeSite.own(url)` |

An app adds more by subclassing it: `activated()` is called each time the
app is in front, also when it starts while the pages are already there, `configure(_:)` and `prepare(_:)` change the web view
before it's used, and its delegate methods say what happens when a page
couldn't be loaded, for instance, as long as they call `super`'s.

An app that's put together with `swiftc` rather than Xcode sources
`apple/native-app.sh`, whose `native_app <triple> <sdk> <directory>`
builds the package for a system and sets `native_app` to what `swiftc`
takes to use it, with the site's framework:

```bash
. ../rife2-native-app/apple/native-app.sh
native_app arm64-apple-ios17.0 iphoneos build/package
swiftc -target arm64-apple-ios17.0 ... "${native_app[@]}" -F build/native/ios -framework mysite
```

`NativeSite.scheme`, `NativeSite.host`, `NativeSite.properties` and
`NativeSite.arguments` are set before the first page, when the app wants
another address than `app://site` or has properties of its own for the
site; setting one after the site started stops a debug build. The texts that
the pages show of their own, like the page that says why a page couldn't be
shown, are in `NativeTexts`, for an app to translate. `NativeSite.shared.get(path)`
answers what's at a path all at once, for what isn't a page in a web view.

An app extension, like a widget, links the package too and asks
`NativeSite` for what it needs; the web view parts aren't available there,
and `NativeSite.isExtension` says that it's one.
The site of an extension isn't told the platform, so its pages get no
script, nor a directory for what lasts, so it keeps cookies only while it
runs. It starts
the site with a heap of 16 MB, since iOS stops an extension that uses more
than a few tens of megabytes; `NativeSite.arguments` changes that. watchOS
has neither a web view nor a target of native-image: a watch app gets what
it shows from the iPhone app, which asks its site.

## Android

The site's library for Android has the bridge of
`android/src/rife/nativeapp/android/rife2_native_app.c` linked into it, and
the app has the classes of `rife.nativeapp.android`. They're written for
Java 17, and use `androidx.webkit`, whose message listener the system's web
view of Android has to support, as an updated one does
(`WebViewFeature.WEB_MESSAGE_LISTENER`). A page learns what the app hears
from a script at its start (`WebViewFeature.DOCUMENT_START_SCRIPT`), or on
an older web view from an object that only answers that.

`./bld app-android` puts an app together around the library, with the
tools of the Android SDK and without Gradle, from what
`nativeApp().androidApp()` says: the app's manifest, resources and Java
sources, the jars that it adds, its version, and the key that signs it.
It compiles these classes into it, from the extension, which has them in
the same version as the bridge, adds `androidx.webkit` and the library, and
checks that the app's classes and these use nothing of Android that came
after `androidApi(...)`, and no class of Java that Android doesn't have,
from what the SDK's list of when each came says, much as Gradle's lint
does. It installs and starts the
app when adb sees an emulator or a device:

```java
nativeApp().androidApp()
    .manifest(new File("android/AndroidManifest.xml"))
    .resources(new File("android/res"))
    .sources(new File("android/java"))
    .version("1.2.0", 52)
    .key(new File(System.getProperty("user.home"), ".android/myapp.jks"),
         new File(System.getProperty("user.home"), ".android/myapp.jks.pass"), "myapp");
```

```console
./bld app-library android app-android
```

`./bld app-android-bundle` makes the same app as the app bundle that Google
Play takes, `build/android/<library name>.aab` unless `bundle(...)` says
otherwise, signed with the same key, which is then the upload key. It links
the resources again in the format of a bundle and packages them with
bundletool, which it fetches once into `~/.rife2/native-app`. A library that
the app takes out of itself when it's installed stays compressed in the apps
that Google Play makes, one that's loaded from the app is kept as it is, on
pages of 16 KB. When adb sees an emulator or a device, it installs the bundle
there as Google Play would, and starts the app.

An app that's built with Gradle adds the classes to its sources, here from
a checkout of this repository beside the app's project:

```groovy
android {
    compileOptions {
        sourceCompatibility JavaVersion.VERSION_17
        targetCompatibility JavaVersion.VERSION_17
    }
    sourceSets {
        main.java.srcDirs += "../../rife2-native-app/android/src"
    }
}

dependencies {
    implementation "androidx.webkit:webkit:1.18.0"
}
```

and puts `build/native/android/libmysite.so` in its `jniLibs/arm64-v8a`.
An app needs API level 29 or later, says what its library is called in
its manifest, `site` when it doesn't:

```xml
<meta-data android:name="rife2.library" android:value="mysite"/>
```

and an activity shows the site with:

```java
public class MainActivity extends NativeActivity {
    @Override
    protected NativePages pages() {
        return new NativePages(this, "/");
    }
}
```

`NativeActivity` hands the pages what they need of it: the result of a
file that was chosen or saved, what's kept when Android takes the activity
away, the activity being in front again, the back gesture and its end. The
back gesture shows that it leaves the app only when there's no page to go
back to, for an app that opts into predictive back, with
`android:enableOnBackInvokedCallback` or a target SDK that makes it the
default. The pages are laid out inside the bars of the system and beside a
camera in the screen, which an app that targets Android 15 or later draws
under, and then above the keyboard too. Otherwise Android moves the window
for the keyboard itself, as `android:windowSoftInputMode` in the manifest
says. An app whose pages go on behind the bars overrides
`fit(View, WindowInsets)`. Its `open(Intent)` opens an address
of the site that an intent names, after the app checked that the intent
is one of its own, since any app can start an exported activity.

and declares the provider that hands a saved file to another app:

```xml
<provider android:name="rife.nativeapp.android.NativeShared" android:authorities="${applicationId}.rife2.files"
          android:exported="false" android:grantUriPermissions="true"/>
```

`NativeSite.library`, `NativeSite.host` and `NativeSite.properties` are set
before the first request, when they aren't what the manifest and the
defaults say, in the `onCreate` of the app's `Application` when
it has widgets, since a widget can ask the site first. The site is at
`https://<package>.invalid`, since a web view of Android only keeps what a
page stores for an address of the web. That address is where the pages
keep what they store, so an app that changes it starts without what its
pages kept before. `NativeSite.get(context, path)`
answers what's at a path all at once. A response that doesn't end, like an
event stream, is cancelled when its request returns, since Android takes an
answer all at once: an `EventSource` in a page gets nothing on Android.

`NativePages` does what it does on Apple's systems, with the same names:
`listen(name, data -> ...)`, `tell(name, data)`, `call(function, arguments, (called, result) -> ...)`,
`press(selector, pressed -> ...)`, `open(address)` and `go(path)`, which
choose the first page before `start`, `back()`, `forward()`, `reload()`,
`canGoBack()`, `canGoForward()`, `loading()` and `whenLoaded(run)`. What
a page tells the app arrives as `org.json` reads it. `call` answers what a
function returned, but not after a promise that it returned was kept,
since Android's web view doesn't wait for one. A subclass says whether
pages `zooms()`, which links out of the site `leaves(Uri)` gives to other
apps, and what's done each time the activity is `activated()`. The texts
that the pages show of their own, the page that says why a page couldn't
be shown and the choice to save or share a file, are in `NativeTexts`, for
an app to translate.

A subclass adds what's its own to the web view in `configure(WebView)`,
called again for the web view that takes the place of one whose pages
Android stopped drawing. The pages ask the app through an object that only
the site's own frames get, so a frame of elsewhere or a sandboxed one can't,
and the app checks where each message comes from. An interface that an app
adds with `addJavascriptInterface` reaches every frame, so it's better
added with `listen`. Nothing but the site loads in the web view; an app
whose pages show what's on the web allows it there with
`setBlockNetworkLoads(false)`, which also needs the `INTERNET` permission.
On Apple's systems, a page can load what's on the web. A link out of the
site goes to Android, except to a file, a content address or an intent,
and to what `leaves(Uri)` refuses; on Apple's systems, a link only leaves
for a scheme of `NativePages.leaving`, which a subclass can change. A
service worker's requests don't reach the app.

`android/resources/META-INF/proguard/rife2-native-app-android.pro` has the
rules that keep R8 from removing what the native library calls by name. An
app that shrinks its code with R8 adds it to its `proguardFiles`.

A web view of Android doesn't hand over what a page posts. The script of
the pages hands it to the app first, for `fetch`, an `XMLHttpRequest` that
isn't synchronous, and a form that doesn't post as plain text. A
synchronous `XMLHttpRequest`, `navigator.sendBeacon` and a worker post
nothing.

## Linux

`linux/rife2_native_app_linux.c` is a whole Linux app: a GTK 4 window with
a WebKitGTK web view, whose requests of the site's scheme are answered by
the site in the library beside it, through [the C functions](#the-c-functions),
while the site writes them. It needs GTK 4 and WebKitGTK 6.0, which Ubuntu
24.04, Debian 13 and Fedora 40 have, and a GNOME runtime of Flatpak too.

It speaks to the pages as an app of Apple does: `window.print()` shows the
print dialog, what the site answers as a file to save asks where to save
it, a link out of the site opens in the browser of the desktop, and a page
that's posted to and sent elsewhere goes there. A page learns from
`rife2NativeApp` that it's in an app on `linux`, which hears nothing that a
page tells it, since the program has no code of an app's own. The site
keeps what lasts in `~/.local/share/<identifier of the app>`. WebKitGTK
doesn't say when it stops waiting for an answer, so an event stream that a
page left is cancelled when the site next writes to it, rather than right
away as in an app of Apple.

`./bld app-linux` puts the app together around the library, from what
`nativeApp().linuxApp()` says, in `build/native/linux-app`, and copies it to
`directory(...)` when that's set, in place of what that directory held:

```java
nativeApp().linuxApp()
    .id("com.example.myapp")
    .name("My App")
    .version("1.2.0", "52")
    .icon(new File("linux/icon.png"))
    .categories("Office");
```

```console
./bld app-library linux app-check linux app-linux
```

| File | What it is |
|---|---|
| `<library name>` | the program, which finds the library beside it |
| `lib<library name>.so` | the site's library |
| `<library name>.ini` | which app it is, and the properties of `nativeApp().property(...)` that the site is told after what the app tells it itself |
| `<id>.desktop` | the desktop entry, which a package installs in `share/applications` |
| `<id>.png` | the icon, when there's one, which a package installs in `share/icons/hicolor/256x256/apps` |

The program starts from its directory, `./mysite`, or from where a package
installs that directory's files. A Flatpak with the GNOME runtime has
everything that it needs, and can be built from the directory on Linux,
in CI for instance. With `RIFE2_NATIVE_APP_START=/some/page` it opens that
page instead of the one of `start(...)`, and with `RIFE2_NATIVE_APP_LOG`
set it prints each request with the status that the site answered.

On Linux, everything runs on that machine, with the GraalVM of
`GRAALVM_HOME`, gcc, pkg-config and the development packages of GTK 4 and
WebKitGTK (`libgtk-4-dev libwebkitgtk-6.0-dev zlib1g-dev` on Debian and
Ubuntu). On a Mac it runs in a Linux container of Docker, which has all of
those and the same GraalVM as the Mac, and which it prepares the first
time. It builds for arm64 there, so an app for x86-64 is built on a Linux
of x86-64.

## Building the native library

The bld extension builds the site with GraalVM's native-image. It's
published to the RIFE2 repository, which a build names with the extension
in `lib/bld/bld-wrapper.properties`:

```
bld.extensions=com.uwyn.rife2:bld-native-app:1.11.0-SNAPSHOT
bld.repositories=MAVEN_CENTRAL,RIFE2_SNAPSHOTS,RIFE2_RELEASES
```

bld keeps the extension it resolved in `lib/bld/bld.cache`, so a newer
snapshot of it is only taken once that file is deleted.

Its build class extends `NativeAppProject` instead of `WebProject`. A native
image can't compile templates while it runs, so the build precompiles them,
and `app-library` stops when there are templates of a type that it
doesn't. The native library has all of them, rendered by a check or not. The
site is asked on the JVM before each build, which needs the servlet API that
RIFE2's interfaces name, but no servlet container:

```java
public class MyBuild extends NativeAppProject {
    public MyBuild() {
        // ...
        repositories = List.of(MAVEN_CENTRAL, RIFE2_SNAPSHOTS, RIFE2_RELEASES);
        scope(compile)
            .include(dependency("com.uwyn.rife2", "rife2", version(1, 11, 0, "SNAPSHOT")));
        scope(provided)
            .include(dependency("jakarta.servlet", "jakarta.servlet-api", version(6, 0, 0)));
        precompileOperation().templateTypes(TemplateType.HTML);

        nativeApp()
            .libraryName("mysite")
            .addresses("/", "/css/site.css", "/nothing-here")
            .walk("com.example.Walk");
    }
}
```

A site that uses continuations, the workflow engine, meta-data merging or
lazy-loading also has its classes instrumented ahead of time, as
[GraalVM Native Image](https://github.com/rife2/rife2/wiki/GraalVM-Native-Image#ahead-of-time-instrumentation)
in RIFE2's wiki describes, since a native image has no java agent.

`nativeApp()` takes these:

| Setting | What it is |
|---|---|
| `libraryName(name)` | the name of the library and its framework, `mysite` for `libmysite.so` and `mysite.framework`; the name of the project when it's not set |
| `bundleIdentifier(identifier)` | the bundle identifier of the framework; the package of the project with `.site` when it's not set |
| `addresses(addresses...)` | the addresses that the site is asked for before each build and by `app-check` |
| `walk(mainClass, arguments...)` | a class whose `main` goes through the site as the app does, with GraalVM's tracing agent |
| `property(name, value)` | a property that the site is told on the JVM and by `app-check`, like the app would tell it |
| `privacyManifest(file)` | the privacy manifest of the framework; without one, it's written from what the library's code uses |
| `simulator(name)` | the simulator of `app-check ios-sim` and `app-simulator ios-sim`; the first iPhone with the newest iOS unless it's set |
| `visionSimulator(name)` | the simulator of `app-check vision-sim` and `app-simulator vision-sim`; the first Apple Vision Pro with the newest visionOS unless it's set |
| `frameworkVersion(version, build)` | the version and the build number in the Info.plist of the frameworks, usually the app's own; the project's version and 1 unless it's set |
| `androidSdk(directory)` | the Android SDK; `ANDROID_HOME`, or `~/Library/Android/sdk`, when it's not set |
| `androidNdk(version)` | the version of the NDK in that SDK, `28.2.13676358` unless it's set |
| `androidApi(level)` | the oldest Android that the library and the app of `app-android` run on, 29 unless it's set |
| `androidBuildTools(version)`, `androidPlatform(level)` | the build tools and the platform of the SDK that `app-android` and `app-android-bundle` use, `35.0.0` and 35 unless they're set |
| `androidApp()` | what `app-android` and `app-android-bundle` put together: `manifest(file)`, `resources(directory)`, `sources(directories...)`, `libraries(jars...)`, `version(name, code)`, `debuggable(boolean)`, `key(keystore, passwordFile, alias)`, which is made when it isn't there yet, `apk(file)`, `bundle(file)` and `install(boolean)` |
| `linuxApp()` | what `app-linux` puts together: `id(identifier)`, the package of the project unless it's set, `name(name)`, `version(name, build)`, `icon(file)`, `start(path)`, `categories(categories...)` and `directory(directory)` |
| `jdkLibraries(directory)` | where `app-jdk-libs` keeps what it builds; `RIFE2_NATIVE_JDK_LIBS`, or `~/.rife2/native-app/jdk-libs`, when it's not set |
| `destinationDirectory(directory)` | where the libraries are built, a directory for each target and the xcframework beside them; `build/native` unless it's set, which `./bld clean` removes. A directory outside `build`, like `native`, keeps them across a clean build |

A build that extends another subclass of `WebProject` than
`NativeAppProject` uses the operations of the commands itself, in commands
of its own that make the jar first:

```java
@BuildCommand(value = "app-library")
public void appLibrary()
throws Exception {
    jar();
    new NativeLibraryOperation().fromProject(this)
        .settings(new NativeAppSettings().libraryName("mysite").addresses("/"))
        .target(Target.MAC)
        .execute();
}
```

`NativeCheckOperation`, `NativeJdkLibrariesOperation`, `AndroidAppOperation`,
`LinuxAppOperation`, `SimulatorOperation` and `PrivacyCheckOperation` are used
the same way.

`NativeAppProject` adds these commands, which run on a Mac, and the ones for `linux` on Linux too:

| Command | What it does |
|---|---|
| `./bld app-library mac\|ios\|ios-sim\|vision\|vision-sim\|android\|linux` | builds `build/native/<target>/`, or that folder of `destinationDirectory(...)`: a framework for Apple's systems, with a privacy manifest that declares what its code uses, a shared library for Android with the bridge linked in, or a shared library for Linux. For iOS and visionOS it also makes `build/native/<name>.xcframework` of the frameworks for their devices and simulators that were built, which Xcode links |
| `./bld app-check mac\|ios-sim\|vision-sim\|android\|linux` | asks the native library for the addresses of `nativeApp().addresses()`, on this Mac, in a simulator (which it boots and shuts down again when it wasn't running), on what adb sees, or on Linux, which a Mac runs in its Linux container, and compares its answers with the JVM's |
| `./bld app-jdk-libs ios\|ios-sim\|android` | builds the JDK libraries that iOS and Android need and GraalVM doesn't ship, once for every app on this Mac; `android` uses the sources that a run for iOS fetched |
| `./bld app-android` | puts an Android app together around the library for Android that was built last, see [Android](#android), and starts it on what adb sees |
| `./bld app-android-bundle` | makes the same app as the app bundle that Google Play takes, see [Android](#android), and installs it from the bundle and starts it on what adb sees |
| `./bld app-linux` | puts a Linux app together around the library for Linux that was built last, see [Linux](#linux) |
| `./bld app-check-privacy path/to/App.app` | checks the privacy manifests of a built app of Apple, its frameworks and its extensions against what their binaries use that Apple asks a reason for, so that App Store Connect doesn't turn a build away for one that's left out and none claims what isn't used |
| `./bld app-simulator ios-sim\|vision-sim ["name"] [boot]` | prints the UDID of the simulator of the settings, or of that name, for a script that installs and launches an app in it, and starts it first with `boot`. A name in lower case without spaces is taken for the next command, as Xcode's names never are |

GraalVM has no target for visionOS, so a library for it is built as one for
iOS is, with the JDK libraries for iOS under the platform of visionOS, and
linked against the SDK of visionOS. Both run the same processor
instructions, and the functions that these libraries call exist on both.

Before every native build, the site is asked for those addresses on the
JVM, and goes through the `main` of `nativeApp().walk(...)` when there is
one, with GraalVM's tracing agent, which records what the library needs
that native-image can't see by itself, like the classes that RIFE2 finds by
reflection for a page. The site is told the platform of the target, as the
app tells it, so pages include their script. An address that the site
answers with a server error stops the build; a 404, like `/nothing-here`
above, is checked like any other answer. An address whose answer changes
each time, like a page with a CSRF token or one whose styles and scripts
have `context:paramRandom` in their address, can't be checked by
`app-check`, and is better left to the walk, as is an event stream,
which the checks end with its request.

The walk is a class of the site's own sources, in `src/main/java`, which
asks for what the app would, posts included. It's run with the properties
that the checks tell the site, in system properties that a `NativeApp`
starts with, among them a directory for what the site keeps that's empty
each time. Here the site has a route that takes the post to `/orders`:

```java
public class Walk {
    public static void main(String[] arguments) {
        try (var app = new NativeApp()) {
            var runner = app.runner();
            runner.handle("/");
            runner.handle("/orders", new SiteRequest(RequestMethod.POST)
                .header("Content-Type", "application/x-www-form-urlencoded")
                .body("title=Leaking+tap"));
        }
    }
}
```

It builds with the GraalVM of `GRAALVM_HOME` when that's set, or else
GraalVM Community Edition 25.5 as sdkman installs it
(`sdk install java 25.5.5.0+3-graalce`), in `SDKMAN_DIR` or `~/.sdkman`.
Android, and Linux from a Mac, only build with that exact version installed by
sdkman, since the container that builds them downloads the same one for Linux,
which it finds by the name of sdkman's directory, and checks it.
`app-jdk-libs` only builds with a GraalVM of JDK 25. Builds for Apple's
systems and for Android also need Xcode with its command line tools, and
python3.
Without the JDK libraries that `app-jdk-libs` builds, a library for iOS
is built with stand-ins, the macOS libraries with the platform of their
object files rewritten, which is fine in the simulator; a library for a
device that ships uses the real ones. Those are built from the sources of
the JDK in GraalVM with the port of OpenJDK's mobile project, which needs
autoconf and GNU make (`brew install autoconf make`) and takes about ten
minutes the first time.

Android also needs Docker, since native-image builds for it in a Linux
container, the NDK, and an emulator or a device to answer what native-image
asks about Android's C types. The first library for Android is built in
this order:

1. `./bld app-jdk-libs ios-sim`, which fetches the sources of the JDK
2. `./bld app-jdk-libs android`, with the emulator or the device running
3. `./bld app-library android`

## Checking a site

On the JVM, before a native build:

```console
java -cp "<the site's classpath>:build/native/mac/static" rife.nativeapp.NativeApp -Dmy.setting=value /some/page /another
```

prints the status, size and CRC-32 of each answer. Here
`build/native/<target>/static` is the copy of `src/main/webapp` that the
native build made. A `-Dname=value` sets a property of the site first, so
`-Drife.nativeapp.platform=ios` asks as an app would, and the system
property `rife.nativeapp.saved` names a directory that gets each answer as
a file. `checks/ask.c`, linked
with the native library, prints the status, size and CRC-32 of the same
addresses, as `address status size crc`, which the two can be compared by;
`./bld app-check` does that.

From the project of the site, with this repository checked out beside it:

```console
../rife2-native-app/checks/android/check.sh build/native/android/libmysite.so "see:Welcome" "tap:Sign in" "see:Your account"
```

builds an app of the Android classes around a library, installs it on
what adb sees, and goes through it: each step waits until the screen shows
a text (`see:`), taps it (`tap:`), types a text where the last tap put the
cursor (`type:Leaking tap`), scrolls down a screen (`scroll:down`), or waits
until the app logged a text (`log:`). The app has a page tell the app what
the app asks it to, through `listen`, `call` and `tell`, and logs that. It
needs build-tools 35.0.0 and platform 35 in the Android SDK. With the Work
Orders example, it goes through a form that posts and one that htmx posts,
which only work when what they post reached the site:

```console
checks/android/check.sh examples/workorders/build/native/android/libworkorders.so \
    "log:hears true" "log:heard ping" "log:told true true" \
    "tap:Sync with the office" "tap:Bakery Lindqvist" "tap:Start the work" "see:In progress" \
    "scroll:down" "scroll:down" "tap:Part" "type:Gas valve" "tap:Add" "see:1 × Gas valve"
```

What the screen shows is read through Android's accessibility, which a web
view sometimes leaves at what a page showed while it loaded; a step that
doesn't see a text that the screenshot of a failure shows is that.

The Swift package has tests, `swift test`, of which the ones that show the
pages of a site in a web view run with a site's library for the Mac:

```console
RIFE2_NATIVE_APP_LIBRARY=$PWD/examples/workorders/build/native/mac/workorders.framework/workorders swift test
```

and one that posts files from a web view with RIFE2's script of the pages,
the one in RIFE2's sources or in its jar:

```console
RIFE2_NATIVE_APP_SCRIPT=path/to/rife2-native-app.js swift test --filter PostedFilesTests
```

`node checks/script/check.mjs path/to/rife2-native-app.js` checks that same
script without a web view.

## More

RIFE2's wiki has what a site needs for a native image, on
[GraalVM Native Image](https://github.com/rife2/rife2/wiki/GraalVM-Native-Image),
and how a site runs without a server, on
[Site Runner](https://github.com/rife2/rife2/wiki/Site-Runner).

The javadocs of the bld extension are at https://rife2.github.io/rife2-native-app/,
and those of `rife.nativeapp` are in RIFE2's at https://rife2.github.io/rife2/.

## License

Licensed under the Apache License 2.0.

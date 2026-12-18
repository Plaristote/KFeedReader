import os

import info
from CraftCore import CraftCore


def webviewChoice():
    # The same rule as cmake/FluxKapWebView.cmake. FLUXKAP_WEBVIEW=WEBENGINE or WEBVIEW in the environment overrides it
    choice = os.environ.get("FLUXKAP_WEBVIEW", "AUTO").upper()

    if choice in ("WEBENGINE", "WEBVIEW"):
        return choice
    # Chromium cannot be built for Android, nor with MinGW
    return "WEBVIEW" if CraftCore.compiler.isAndroid or CraftCore.compiler.isMinGW() else "WEBENGINE"


class subinfo(info.infoclass):
    def setTargets(self):
        self.displayName = "FluxKap"
        self.description = "RSS/Atom/JSON feed aggregator"
        self.svnTargets["master"] = "https://github.com/Plaristote/KFeedReader.git|master"
        self.svnTargets["kf5"] = "https://github.com/Plaristote/KFeedReader.git|kf5"
        self.defaultTarget = "master"

    def setDependencies(self):
        self.buildDependencies["kde/frameworks/extra-cmake-modules"] = "default"
        self.buildDependencies["dev-utils/pkg-config"] = "default"
        self.runtimeDependencies["libs/qt/qtbase"] = "default"
        self.runtimeDependencies["libs/qt/qtdeclarative"] = "default"
        self.runtimeDependencies["libs/qt/qtsvg"] = "default"
        self.runtimeDependencies["libs/qt/qtmultimedia"] = "default"
        self.runtimeDependencies["kirigami"] = "default"
        self.runtimeDependencies["kirigami-addons"] = "default"
        self.runtimeDependencies["kcoreaddons"] = "default"
        self.runtimeDependencies["kconfig"] = "default"
        self.runtimeDependencies["ki18n"] = "default"
        self.runtimeDependencies["kiconthemes"] = "default"
        self.runtimeDependencies["breeze-icons"] = "default"
        if webviewChoice() == "WEBENGINE":
            self.runtimeDependencies["libs/qt/qtwebengine"] = "default"
        else:
            self.runtimeDependencies["libs/qt/qtwebview"] = "default"
        if not CraftCore.compiler.isAndroid:
            self.runtimeDependencies["breeze"] = "default"
            # the widget style of the desktop: it was copied by hand into the Windows package
            self.runtimeDependencies["qqc2-desktop-style"] = "default"
        if CraftCore.compiler.isMinGW():
            self.runtimeDependencies["libs/runtime"] = None


from Package.CMakePackageBase import *


class Package(CMakePackageBase):
    def __init__(self, **kwargs):
        CMakePackageBase.__init__(self, **kwargs)
        CMakePackageBase.buildTests = False
        self.addConfigureArguments("-DFLUXKAP_WEBVIEW=" + webviewChoice())
        if CraftCore.compiler.isAndroid:
            # no yt-dlp to run on a phone
            self.addConfigureArguments("-DFLUXKAP_SITE_DOWNLOADERS=OFF")

    def addConfigureArguments(self, *arguments):
        # Craft keeps these as a list in recent versions and as a string in older ones
        current = self.subinfo.options.configure.args
        if isinstance(current, str):
            self.subinfo.options.configure.args = (current + " " + " ".join(arguments)).strip()
        else:
            self.subinfo.options.configure.args = list(current or []) + list(arguments)

    def createPackage(self):
        self.defines["appname"] = "fluxkap"
        self.defines["icon"] = self.blueprintDir() / "FluxKap.ico"
        self.defines["icon_png"] = self.sourceDir() / "src/contents/icons/org.kde.fluxkap.png"
        # self.defines["shortcuts"]
        if not CraftCore.compiler.isLinux:
            self.ignoredPackages.append("libs/dbus")
        return super().createPackage()

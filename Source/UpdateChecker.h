// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Anotr Fuckn Plugn
//
// Update check: asks GitHub for the latest release of Creme74/Every-Clipper (tag "vX.Y", with the installer
// "Every-Clipper-X.Y.pkg" attached) and compares it with this build's version. One shared instance per
// process (juce::SharedResourcePointer); the request runs on its own thread, the editor polls the result.
// Automatic checks: when an editor opens, at most once a day, unless turned off in the menu. The last answer
// is kept in ~/Library/Application Support/Every Clipper/Every Clipper.settings, so it shows at once.
// Nothing is sent but a plain HTTPS GET of a public page.
#pragma once
#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>

namespace ec
{
class UpdateChecker : private juce::Thread
{
public:
    enum class Status { unknown, checking, upToDate, available, failed };

    static constexpr const char* releaseApi = "https://api.github.com/repos/Creme74/Every-Clipper/releases/latest";

    UpdateChecker() : juce::Thread ("Every Clipper update check")
    {
        juce::PropertiesFile::Options o;
        o.applicationName = "Every Clipper";
        o.folderName = "Every Clipper";
        o.filenameSuffix = "settings";
        o.osxLibrarySubFolder = "Application Support";
        settings = std::make_unique<juce::PropertiesFile> (o);
        const juce::ScopedLock sl (lock);
        latest = settings->getValue ("latestVersion");
        download = settings->getValue ("downloadUrl");
        if (latest.isNotEmpty()) status = isNewer (latest, currentVersion()) ? Status::available : Status::upToDate;
    }
    ~UpdateChecker() override { stopThread (6000); }

    static juce::String currentVersion()
    {
       #ifdef JucePlugin_VersionString
        return JucePlugin_VersionString;
       #else
        return "0";
       #endif
    }

    bool isAutoCheckOn() const { return settings->getBoolValue ("autoCheck", true); }
    void setAutoCheck (bool on) { settings->setValue ("autoCheck", on); settings->saveIfNeeded(); }

    // Message thread. checkIfDue: the automatic check (on, and none in the last 24 h).
    void checkIfDue()
    {
        const auto last = (juce::int64) settings->getDoubleValue ("lastCheck", 0.0);
        if (isAutoCheckOn() && juce::Time::currentTimeMillis() - last > 24 * 3600 * 1000LL) checkNow();
    }
    void checkNow()
    {
        if (isThreadRunning()) return;
        { const juce::ScopedLock sl (lock); status = Status::checking; }
        startThread (juce::Thread::Priority::low);
    }

    // A release found (also used by the tests): sets the version, the link and the status, in memory only.
    void applyResult (const juce::String& version, const juce::String& url)
    {
        const juce::ScopedLock sl (lock);
        latest = version; download = url;
        status = isNewer (latest, currentVersion()) ? Status::available : Status::upToDate;
    }

    Status getStatus() const { const juce::ScopedLock sl (lock); return status; }
    juce::String getLatest() const { const juce::ScopedLock sl (lock); return latest; }
    juce::URL getDownload() const { const juce::ScopedLock sl (lock); return juce::URL (download); }

    // "v1.2.0" / "1.2" -> { 1, 2, 0 }; newer when the first different number is higher.
    static bool isNewer (const juce::String& a, const juce::String& b)
    {
        auto parts = [] (juce::String s)
        {
            s = s.trimCharactersAtStart ("vV ");
            juce::Array<int> p;
            for (auto& t : juce::StringArray::fromTokens (s, ".", "")) p.add (t.getIntValue());
            while (p.size() < 3) p.add (0);
            return p;
        };
        const auto x = parts (a), y = parts (b);
        for (int i = 0; i < 3; ++i)
            if (x[i] != y[i]) return x[i] > y[i];
        return false;
    }

    // GitHub's "latest release" JSON -> version (tag) and download link (the .pkg asset, else the release page).
    static bool parseRelease (const juce::String& json, juce::String& version, juce::String& url)
    {
        const auto v = juce::JSON::parse (json);
        version = v.getProperty ("tag_name", {}).toString().trimCharactersAtStart ("vV ");
        url = v.getProperty ("html_url", {}).toString();
        if (auto* assets = v.getProperty ("assets", {}).getArray())
            for (auto& a : *assets)
                if (a.getProperty ("name", {}).toString().endsWithIgnoreCase (".pkg"))
                {
                    url = a.getProperty ("browser_download_url", {}).toString();
                    break;
                }
        return version.isNotEmpty() && url.startsWith ("https://");
    }

private:
    void run() override
    {
        int code = 0;
        juce::String body;
        const auto opts = juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                              .withConnectionTimeoutMs (5000)
                              .withExtraHeaders ("Accept: application/vnd.github+json\r\nUser-Agent: Every-Clipper")
                              .withStatusCode (&code)
                              .withProgressCallback ([this] (int, int) { return ! threadShouldExit(); });
        if (auto in = juce::URL (releaseApi).createInputStream (opts))
            body = in->readEntireStreamAsString();

        juce::String v, u;
        const bool ok = code == 200 && parseRelease (body, v, u);
        if (ok) applyResult (v, u);
        else                                             // no network, no release yet...: keep the last answer
        {
            const juce::ScopedLock sl (lock);
            status = latest.isEmpty() ? Status::failed : (isNewer (latest, currentVersion()) ? Status::available : Status::upToDate);
        }
        settings->setValue ("lastCheck", (double) juce::Time::currentTimeMillis());   // PropertiesFile locks itself
        if (ok) { settings->setValue ("latestVersion", v); settings->setValue ("downloadUrl", u); }
        settings->saveIfNeeded();
    }

    std::unique_ptr<juce::PropertiesFile> settings;
    juce::CriticalSection lock;
    Status status = Status::unknown;
    juce::String latest, download;
};
}

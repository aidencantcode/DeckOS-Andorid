// DeckOS - underclocking, the parts with no state (Underclock.h has the rest)
// A port of ClusterTune's core (github.com/AurelioB/ClusterTune, MIT, 1.5.0 @ cdd223d; file map in
// docs/clustertune-port.md):
//  - detect():      CpuPolicyDetector + GpuPolicyDetector - every cpufreq policy with its frequency table,
//                   and the GPU's max clock (KGSL first, then devfreq)
//  - parseShare() / encodeShare(): ProfileJsonCodec - ClusterTune's export file, so profiles move both ways
//  - script():      what HostFilesystem, HostMinimumProtection and HostGovernorSettings do, as one shell
//                   script for PServer: the governor, the minimum lowered, the cap, then the minimum the
//                   profile asks for. Caps and minimums are made read-only so vendor services can't raise
//                   them back; Stock gives both their own permissions back
// All frequencies: CPU in kHz (as cpufreq), GPU in Hz (as KGSL).

#pragma once

#include <QByteArray>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QVector>


namespace deckos {
namespace uc {

/// how the clock follows the load ("walt", "schedutil"...); absent if the kernel lists none
struct Governor {
    QString path;
    QStringList names;          // what the kernel offers
    QString current;
    QString normal;             // the device's own, seen while no profile sets one (Underclock)
    QStringList used;           // the ones DeckOS's profiles set: only these are ever put back to `normal`
    bool present() const { return !path.isEmpty(); }
};

struct Cluster {
    int policy = 0;
    QVector<int> cpus;          // the cores in it
    QVector<int> freqs;         // selectable maximums, ascending
    int stock = 0;              // the highest one (Stock)
    int current = 0;            // scaling_max_freq now
    int hwMin = 0;              // the lowest safe minimum (to lower an OEM-raised scaling_min_freq)
    int currentMin = 0;         // scaling_min_freq now
    QString maxPath;
    QString minPath;
    Governor gov;
};

struct Gpu {
    bool present = false;
    QVector<int> freqs;         // ascending; may be empty (then any value up to stock)
    int stock = 0;
    int current = 0;
    int hwMin = 0;
    QString maxPath;
    QString minPath;            // empty if there is none
    Governor gov;
};

struct Device {
    QVector<Cluster> clusters;
    Gpu gpu;
    QString soc;                // ro.soc.model etc., e.g. CQ8725S (Snapdragon 8 Elite)
    QMap<QString, int> modes;   // the files' own permissions (0664), before DeckOS made one read-only
    bool valid() const { return !clusters.isEmpty(); }
    const Cluster* cluster(int policy) const;
};

struct Profile {
    QString id;
    QString name;
    bool bundled = false;       // came from ClusterTune's presets (still editable, like upstream)
    QMap<int, int> cpu;         // policy -> kHz; a policy that isn't there stays at Stock
    int gpu = 0;                // Hz; 0 = Stock
    // ClusterTune 1.5's "controls", all optional
    QMap<int, int> cpuMin;      // policy -> kHz; not there: as low as the chip goes
    QMap<int, QString> cpuGov;  // policy -> governor; not there: the device's own
    QString gpuGov;             // "" = the device's own
    bool sameLimits(const Profile& o) const
    {
        return cpu == o.cpu && gpu == o.gpu && cpuMin == o.cpuMin && cpuGov == o.cpuGov && gpuGov == o.gpuGov;
    }
};

/// root: "" for the real /sys, or a folder holding a copy of its tree (PC simulation, tests).
/// gpuStockSeen: the highest GPU maximum seen before (kernels without a frequency list).
/// modesSeen: Device::modes of an earlier look, for files that are read-only now.
Device detect(const QString& root, int gpuStockSeen = 0, const QMap<QString, int>& modesSeen = {});

/// ClusterTune's share/export file ({schemaVersion, socModel, profiles:[{id, name, maxFrequencies:
/// {"policy": kHz}, gpuMaxFrequencyHz, controls: {minFrequencies, cpuGovernors, gpuGovernor}}]}), also its bundled preset files. Bad input: empty list.
QVector<Profile> parseShare(const QByteArray& json);
QByteArray encodeShare(const QVector<Profile>& profiles, const QString& soc);

/// ClusterTune's presets for this chip that fit the device (BundledProfileProvider); for chips it has
/// none for, DeckOS's own three steps (~85 / 70 / 55 % of each cluster's top, ids "deckos_...")
QVector<Profile> bundledFor(const Device& device);
bool isDeckosPreset(const Profile& p);

/// every value is one this device has (ClusterTune's import check)
bool fits(const Profile& profile, const Device& device);

/// the value written for a cluster: the profile's, snapped down to the table; Stock if it has none
int cpuTarget(const Profile* profile, const Cluster& cluster);
int gpuTarget(const Profile* profile, const Gpu& gpu);
/// the minimum a profile asks for, never above its maximum; 0 = none asked
int cpuMinTarget(const Profile* profile, const Cluster& cluster);
/// the governor a profile asks for if the kernel has it, else ""
QString cpuGovTarget(const Profile* profile, const Cluster& cluster);
QString gpuGovTarget(const Profile* profile, const Gpu& gpu);

/// the shell script that applies `profile` (nullptr = Stock) - run by PServer as a privileged user
QString script(const Device& device, const Profile* profile, const QString& label);

/// what the script does, done directly to a simulated tree (PC); returns false if a file is missing
bool applyToTree(const Device& device, const Profile* profile);

/// "2.75 GHz", "806 MHz"
QString formatKHz(int kHz);
QString formatHz(int hz);
/// "Snapdragon 8 Elite" for CQ8725S etc., "" if unknown
QString chipName(const QString& soc);

} // namespace uc
} // namespace deckos

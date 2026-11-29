#pragma once

#include "WinTarget.h"

/*
w32time tuning: the "High accuracy" settings, for the setup program's checkbox.

Without tuning, w32time polls a provider every 2^10 to 2^15 s and corrects the clock in large
steps, which wastes PTP's accuracy. The High accuracy set is what Microsoft recommends in
"Configuring systems for high accuracy" (learn.microsoft.com, Windows Time service), plus
SpikeWatchPeriod:

  Config\MinPollInterval       6     2^6 = 64 s
  Config\MaxPollInterval       6     64 s
  Config\UpdateInterval        100   in 10 ms units: phase correction every 1 s
  Config\FrequencyCorrectRate  2
  Config\UtilizeSslTimeData    0     Secure Time Seeding off. Takes effect at the next reboot.
  NtpClient\SpecialPollInterval 64   s; used only by the NTP client
  Config\SpikeWatchPeriod      60    s (default 900). Not in Microsoft's list: an offset of
                                     LargePhaseOffset (5 s) or more is ignored for this long before
                                     w32time accepts it, so after a real jump (a new grandmaster,
                                     the clock set by hand) the default leaves the clock wrong for
                                     15 minutes.

Nothing else is touched. The settings apply to w32time as a whole, whichever provider is used.

Turning High accuracy off restores the values that were there before it was turned on. They are
kept in the PreviousTuning subkey of the PrelPtp provider key, under their own names. The subkey
exists only while there is a complete copy. A value that didn't exist has no entry, and restoring
deletes it.
The copy exists only while High accuracy is in effect because this program set it:
  - turning High accuracy on, when it isn't already in effect, saves the current values first;
  - turning it off, or uninstalling, restores them and deletes the copy;
  - whenever the current values are found not to be the High accuracy set, something else has
    changed them since, presumably for a reason: the copy is out of date and is deleted, so it
    can never undo later tuning.
High accuracy set by something else (no copy) is left alone: there is nothing to go back to.

Group Policy (HKLM\SOFTWARE\Policies\Microsoft\W32Time) overrides these registry values. If it
sets any of them, the setup program doesn't change the tuning.

The decisions (IsHighAccuracy, PlanTuning) are kept apart from the registry calls so that they can
be unit tested.
*/

enum class ETuningKey { Config, NtpClient };

struct STuningValueInfo {
  const wchar_t* Name;
  ETuningKey Key;
  DWORD HighAccuracy;
  bool NeedsReboot;     //a change takes effect only when the computer restarts
};

static const int TUNING_VALUE_COUNT = 7;
extern const STuningValueInfo TuningValues[TUNING_VALUE_COUNT];

//one registry value: absent, or a DWORD
struct STuningValue {
  bool Present;
  DWORD Value;
  bool operator==(const STuningValue& Other) const {
    return (Present == Other.Present) && (!Present || (Value == Other.Value));
  }
  bool operator!=(const STuningValue& Other) const { return !(*this == Other); }
};

//the values, in the order of TuningValues
struct STuning {
  STuningValue Values[TUNING_VALUE_COUNT];
  //the NtpClient key exists. If it doesn't, its values are left out of everything: the key is
  //not created.
  bool NtpClientKey;
};

void HighAccuracyTuning(STuning& out_Tuning);

//every value is the High accuracy one
bool IsHighAccuracy(const STuning& Current);

//what the checkbox shows
enum class ETuningState {
  NotTuned,             //unchecked
  HighAccuracy,         //checked: set by this program, which can restore what was there before
  HighAccuracyExternal, //checked and disabled: set by something else; nothing to restore
  Policy                //disabled: Group Policy sets some of the values
};

ETuningState TuningState(const STuning& Current, bool HaveSavedCopy, bool PolicySet);

struct STuningChange {
  int Index;            //into TuningValues
  STuningValue Value;   //to write; not Present: delete the value
};

struct STuningPlan {
  bool SaveCopy;        //save Current as the copy, before changing anything
  bool DeleteCopy;      //after the changes
  int Count;
  STuningChange Changes[TUNING_VALUE_COUNT];
  bool NeedsReboot;     //a change takes effect only when the computer restarts
  bool Empty() const { return !SaveCopy && !DeleteCopy && (Count == 0); }
};

//What to do for the checkbox's state (HighAccuracy: checked) given the registry. Saved: the copy,
//or nullptr if there is none. Uninstall plans for HighAccuracy = false. Only values that change are
//written. Group Policy is the caller's business.
void PlanTuning(bool HighAccuracy, const STuning& Current, const STuning* Saved, STuningPlan& out_Plan);


//---- the registry

void LoadTuning(STuning& out_Tuning);

//the copy in the PrelPtp provider key; false if there is none
bool LoadSavedTuning(STuning& out_Saved);

//Group Policy sets one of the values
bool TuningPolicySet();

//Carries out the plan: the copy (needing the PrelPtp provider key, which isn't created), then the
//values. If the copy can't be saved, nothing is changed; if a value can't be restored, the copy is
//kept. Returns false if anything failed.
bool ApplyTuning(const STuningPlan& Plan, const STuning& Current);

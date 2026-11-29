#include "W32TimeTuning.h"
#include "Util.h"
#include <strsafe.h>

const STuningValueInfo TuningValues[TUNING_VALUE_COUNT] = {
  { L"MinPollInterval",      ETuningKey::Config,    6,   false },
  { L"MaxPollInterval",      ETuningKey::Config,    6,   false },
  { L"UpdateInterval",       ETuningKey::Config,    100, false },
  { L"FrequencyCorrectRate", ETuningKey::Config,    2,   false },
  { L"SpikeWatchPeriod",     ETuningKey::Config,    60,  false },
  { L"UtilizeSslTimeData",   ETuningKey::Config,    0,   true },
  { L"SpecialPollInterval",  ETuningKey::NtpClient, 64,  false },
};

//a value that can't be read or written because its key doesn't exist
static bool Skipped(const STuning& Tuning, int Index) {
  return (TuningValues[Index].Key == ETuningKey::NtpClient) && !Tuning.NtpClientKey;
}

void HighAccuracyTuning(STuning& out_Tuning) {
  for (int i = 0; i < TUNING_VALUE_COUNT; ++i)
    out_Tuning.Values[i] = { true, TuningValues[i].HighAccuracy };
  out_Tuning.NtpClientKey = true;
}

bool IsHighAccuracy(const STuning& Current) {
  for (int i = 0; i < TUNING_VALUE_COUNT; ++i) {
    if (Skipped(Current, i))
      continue;
    const STuningValue& v = Current.Values[i];
    if (!v.Present || (v.Value != TuningValues[i].HighAccuracy))
      return false;
  }
  return true;
}

ETuningState TuningState(const STuning& Current, bool HaveSavedCopy, bool PolicySet) {
  if (PolicySet)
    return ETuningState::Policy;
  if (!IsHighAccuracy(Current))
    return ETuningState::NotTuned;
  return HaveSavedCopy ? ETuningState::HighAccuracy : ETuningState::HighAccuracyExternal;
}

static void AddChange(STuningPlan& Plan, int Index, const STuningValue& Value) {
  STuningChange& c = Plan.Changes[Plan.Count++];
  c.Index = Index;
  c.Value = Value;
  if (TuningValues[Index].NeedsReboot)
    Plan.NeedsReboot = true;
}

void PlanTuning(bool HighAccuracy, const STuning& Current, const STuning* Saved, STuningPlan& out_Plan) {
  ZeroMemory(&out_Plan, sizeof(out_Plan));
  bool high_accuracy_now = IsHighAccuracy(Current);

  if (HighAccuracy) {
    if (high_accuracy_now)
      return;   //already: by this program (keep the copy) or by something else (nothing to save)
    //any copy is out of date: replaced by what is there now
    out_Plan.SaveCopy = true;
    STuning target;
    HighAccuracyTuning(target);
    for (int i = 0; i < TUNING_VALUE_COUNT; ++i)
      if (!Skipped(Current, i) && (Current.Values[i] != target.Values[i]))
        AddChange(out_Plan, i, target.Values[i]);
    return;
  }

  if (Saved == nullptr)
    return;   //nothing to restore
  out_Plan.DeleteCopy = true;
  if (!high_accuracy_now)
    return;   //changed by something else since: the copy is out of date
  for (int i = 0; i < TUNING_VALUE_COUNT; ++i)
    if (!Skipped(Current, i) && !Skipped(*Saved, i) && (Current.Values[i] != Saved->Values[i]))
      AddChange(out_Plan, i, Saved->Values[i]);
}


//---- the registry

static const wchar_t* ConfigKeyName = L"SYSTEM\\CurrentControlSet\\Services\\W32Time\\Config";
static const wchar_t* PolicyConfigKeyName = L"SOFTWARE\\Policies\\Microsoft\\W32Time\\Config";
static const wchar_t* PolicyNtpClientKeyName = L"SOFTWARE\\Policies\\Microsoft\\W32Time\\TimeProviders\\NtpClient";
static const wchar_t* SavedKeyName = L"PreviousTuning";   //subkey of the PrelPtp provider key

static bool OpenKey(ETuningKey Key, REGSAM Access, HKEY& out_Key) {
  wchar_t key_name[0x80];
  if (Key == ETuningKey::Config)
    StringCchCopy(key_name, ARRAYSIZE(key_name), ConfigKeyName);
  else
    GetProviderKeyName(key_name, L"NtpClient", ARRAYSIZE(key_name));
  return RegOpenKeyEx(HKEY_LOCAL_MACHINE, key_name, 0, Access, &out_Key) == ERROR_SUCCESS;
}

static bool OpenPrelPtpKey(REGSAM Access, HKEY& out_Key) {
  wchar_t key_name[0x80];
  GetProviderKeyName(key_name, ProviderName, ARRAYSIZE(key_name));
  return RegOpenKeyEx(HKEY_LOCAL_MACHINE, key_name, 0, Access, &out_Key) == ERROR_SUCCESS;
}

static bool OpenSavedKey(REGSAM Access, HKEY& out_Key) {
  wchar_t key_name[0xA0];
  GetProviderKeyName(key_name, ProviderName, ARRAYSIZE(key_name));
  StringCchCat(key_name, ARRAYSIZE(key_name), L"\\");
  StringCchCat(key_name, ARRAYSIZE(key_name), SavedKeyName);
  return RegOpenKeyEx(HKEY_LOCAL_MACHINE, key_name, 0, Access, &out_Key) == ERROR_SUCCESS;
}

static STuningValue ReadValue(HKEY Key, const wchar_t* Name) {
  STuningValue v = { false, 0 };
  v.Present = RegRead(Key, Name, v.Value);
  if (!v.Present)
    v.Value = 0;
  return v;
}

//absent: deleted (already absent counts as done)
static bool WriteValue(HKEY Key, const wchar_t* Name, const STuningValue& Value) {
  if (Value.Present)
    return RegWrite(Key, Name, Value.Value);
  LSTATUS status = RegDeleteValue(Key, Name);
  return (status == ERROR_SUCCESS) || (status == ERROR_FILE_NOT_FOUND);
}

void LoadTuning(STuning& out_Tuning) {
  ZeroMemory(&out_Tuning, sizeof(out_Tuning));
  HKEY config = nullptr, ntp_client = nullptr;
  OpenKey(ETuningKey::Config, KEY_QUERY_VALUE, config);
  out_Tuning.NtpClientKey = OpenKey(ETuningKey::NtpClient, KEY_QUERY_VALUE, ntp_client);
  for (int i = 0; i < TUNING_VALUE_COUNT; ++i) {
    HKEY key = (TuningValues[i].Key == ETuningKey::Config) ? config : ntp_client;
    if (key != nullptr)
      out_Tuning.Values[i] = ReadValue(key, TuningValues[i].Name);
  }
  if (config != nullptr)
    RegCloseKey(config);
  if (ntp_client != nullptr)
    RegCloseKey(ntp_client);
}

bool LoadSavedTuning(STuning& out_Saved) {
  ZeroMemory(&out_Saved, sizeof(out_Saved));
  out_Saved.NtpClientKey = true;
  HKEY key;
  if (!OpenSavedKey(KEY_QUERY_VALUE, key))
    return false;
  for (int i = 0; i < TUNING_VALUE_COUNT; ++i)
    out_Saved.Values[i] = ReadValue(key, TuningValues[i].Name);
  RegCloseKey(key);
  return true;
}

static bool PolicyKeyHasValue(const wchar_t* KeyName, ETuningKey Which) {
  HKEY key;
  if (RegOpenKeyEx(HKEY_LOCAL_MACHINE, KeyName, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
    return false;
  bool found = false;
  for (int i = 0; (i < TUNING_VALUE_COUNT) && !found; ++i)
    found = (TuningValues[i].Key == Which) &&
      (RegQueryValueEx(key, TuningValues[i].Name, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS);
  RegCloseKey(key);
  return found;
}

bool TuningPolicySet() {
  return PolicyKeyHasValue(PolicyConfigKeyName, ETuningKey::Config) ||
    PolicyKeyHasValue(PolicyNtpClientKeyName, ETuningKey::NtpClient);
}

static bool DeleteCopy() {
  HKEY prel_ptp;
  if (!OpenPrelPtpKey(KEY_SET_VALUE | KEY_QUERY_VALUE | DELETE | KEY_ENUMERATE_SUB_KEYS, prel_ptp))
    return true;   //no PrelPtp key, no copy
  LSTATUS status = RegDeleteTree(prel_ptp, SavedKeyName);
  RegCloseKey(prel_ptp);
  return (status == ERROR_SUCCESS) || (status == ERROR_FILE_NOT_FOUND);
}

//The key exists only with every value in it: any old copy goes first, and the key goes again if
//a value can't be written. A value that didn't exist has no entry.
static bool SaveCopy(const STuning& Current) {
  if (!DeleteCopy())
    return false;
  HKEY prel_ptp;
  if (!OpenPrelPtpKey(KEY_CREATE_SUB_KEY, prel_ptp))
    return false;   //not created here: SaveConfiguration creates it
  HKEY key;
  bool ok = RegCreateKeyEx(prel_ptp, SavedKeyName, 0, nullptr, 0, KEY_SET_VALUE | KEY_QUERY_VALUE, nullptr, &key, nullptr) == ERROR_SUCCESS;
  RegCloseKey(prel_ptp);
  if (!ok)
    return false;
  for (int i = 0; i < TUNING_VALUE_COUNT; ++i)
    if (Current.Values[i].Present)
      ok &= RegWrite(key, TuningValues[i].Name, Current.Values[i].Value);
  RegCloseKey(key);
  if (!ok)
    DeleteCopy();
  return ok;
}

bool ApplyTuning(const STuningPlan& Plan, const STuning& Current) {
  if (Plan.SaveCopy && !SaveCopy(Current))
    return false;

  bool ok = true;
  HKEY config = nullptr, ntp_client = nullptr;
  for (int i = 0; i < Plan.Count; ++i) {
    const STuningChange& c = Plan.Changes[i];
    const STuningValueInfo& info = TuningValues[c.Index];
    HKEY& key = (info.Key == ETuningKey::Config) ? config : ntp_client;
    if ((key == nullptr) && !OpenKey(info.Key, KEY_SET_VALUE | KEY_QUERY_VALUE, key)) {
      key = nullptr;
      ok = false;
      continue;
    }
    ok &= WriteValue(key, info.Name, c.Value);
  }
  if (config != nullptr)
    RegCloseKey(config);
  if (ntp_client != nullptr)
    RegCloseKey(ntp_client);

  //kept if restoring failed, so that it can be tried again
  if (Plan.DeleteCopy && ok)
    ok = DeleteCopy();
  return ok;
}

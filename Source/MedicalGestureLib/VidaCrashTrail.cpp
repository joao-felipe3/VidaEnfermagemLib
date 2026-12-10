#include "VidaCrashTrail.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/TextRenderComponent.h"
#include "Engine/TextRenderActor.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMemory.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if PLATFORM_ANDROID
#include "Android/AndroidApplication.h"
#endif

namespace {

// Passos marcados com este texto indicam que o garrote chegou a ser apertado
const TCHAR *TightenTag = TEXT("APERTO");
const TCHAR *DoneLine = TEXT("OK");
// Sobreviveu a este tempo sem novo passo: o trecho é considerado concluído
constexpr double SafeSeconds = 20.0;

bool bLoaded = false;
bool bArmed = false;
bool bVeinsDisabled = false;
double LastMarkTime = 0.0;
int32 FramesAfterTighten = -1;
double NextAliveMark = 0.0;
double TightenTime = 0.0;
FString CrashReport;

FString TrailPath() { return FPaths::ProjectSavedDir() / TEXT("VidaTrail.txt"); }
FString ReportPath() { return FPaths::ProjectSavedDir() / TEXT("VidaCrash.txt"); }

void Append(const FString &Line) {
  FFileHelper::SaveStringToFile(
      Line + LINE_TERMINATOR, *TrailPath(),
      FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(),
      FILEWRITE_Append);
}

/** Motivo que o Android registrou para o último fechamento do app (API 30+). */
bool QueryAndroidExit(int32 &OutReason, int32 &OutStatus) {
  bool bFound = false;
#if PLATFORM_ANDROID
  JNIEnv *Env = FAndroidApplication::GetJavaEnv();
  jobject Activity = FAndroidApplication::GetGameActivityThis();
  if (!Env || !Activity || Env->PushLocalFrame(16) != 0) {
    return false;
  }
  // Qualquer exceção Java encerra a consulta sem derrubar o app
  auto Failed = [Env]() {
    if (Env->ExceptionCheck()) {
      Env->ExceptionClear();
      return true;
    }
    return false;
  };
  do {
    jclass ActivityClass = Env->GetObjectClass(Activity);
    jmethodID GetService = Env->GetMethodID(
        ActivityClass, "getSystemService",
        "(Ljava/lang/String;)Ljava/lang/Object;");
    if (Failed() || !GetService) {
      break;
    }
    jmethodID GetPackage = Env->GetMethodID(ActivityClass, "getPackageName",
                                            "()Ljava/lang/String;");
    if (Failed() || !GetPackage) {
      break;
    }
    jstring ServiceName = Env->NewStringUTF("activity");
    jobject Manager =
        Env->CallObjectMethod(Activity, GetService, ServiceName);
    if (Failed() || !Manager) {
      break;
    }
    jobject Package = Env->CallObjectMethod(Activity, GetPackage);
    if (Failed() || !Package) {
      break;
    }
    jmethodID GetExits = Env->GetMethodID(
        Env->GetObjectClass(Manager), "getHistoricalProcessExitReasons",
        "(Ljava/lang/String;II)Ljava/util/List;");
    if (Failed() || !GetExits) {
      break;
    }
    jobject List = Env->CallObjectMethod(Manager, GetExits, Package, 0, 1);
    if (Failed() || !List) {
      break;
    }
    jclass ListClass = Env->GetObjectClass(List);
    jmethodID Size = Env->GetMethodID(ListClass, "size", "()I");
    jmethodID Get = Env->GetMethodID(ListClass, "get", "(I)Ljava/lang/Object;");
    if (Failed() || !Size || !Get || Env->CallIntMethod(List, Size) < 1) {
      break;
    }
    jobject Info = Env->CallObjectMethod(List, Get, 0);
    if (Failed() || !Info) {
      break;
    }
    jclass InfoClass = Env->GetObjectClass(Info);
    jmethodID Reason = Env->GetMethodID(InfoClass, "getReason", "()I");
    jmethodID Status = Env->GetMethodID(InfoClass, "getStatus", "()I");
    if (Failed() || !Reason || !Status) {
      break;
    }
    OutReason = Env->CallIntMethod(Info, Reason);
    OutStatus = Env->CallIntMethod(Info, Status);
    bFound = !Failed();
  } while (false);
  Env->PopLocalFrame(nullptr);
#endif
  return bFound;
}

FString ReasonName(int32 Reason) {
  switch (Reason) {
  case 1: return TEXT("o proprio app encerrou");
  case 2: return TEXT("encerrado por sinal");
  case 3: return TEXT("FALTA DE MEMORIA");
  case 4: return TEXT("falha em Java");
  case 5: return TEXT("falha de codigo nativo");
  case 6: return TEXT("app travado (ANR)");
  case 9: return TEXT("uso excessivo de recursos");
  case 10: return TEXT("fechado pelo usuario");
  case 11: return TEXT("parado pelo usuario");
  default: return TEXT("outro");
  }
}

/** Uma vez por execução: verifica se a anterior parou no meio do garrote. */
void LoadPreviousRun() {
  if (bLoaded) {
    return;
  }
  bLoaded = true;

  TArray<FString> Lines;
  FFileHelper::LoadFileToStringArray(Lines, *TrailPath());
  Lines.RemoveAll([](const FString &L) { return L.IsEmpty(); });

  if (Lines.Num() > 0 && Lines.Last() != DoneLine) {
    int32 Reason = 0;
    int32 Status = 0;
    const bool bHasReason = QueryAndroidExit(Reason, Status);
    // Fechar pelo menu do óculos não é falha
    if (!bHasReason || (Reason != 10 && Reason != 11)) {
      // Só os passos desde o último trecho concluído interessam
      const int32 LastDone = Lines.FindLast(FString(DoneLine));
      if (LastDone != INDEX_NONE) {
        Lines.RemoveAt(0, LastDone + 1);
      }
      FString Report = TEXT("O APP FECHOU NA ULTIMA VEZ\n");
      if (bHasReason) {
        Report += FString::Printf(TEXT("Android: %s (%d/%d)\n"),
                                  *ReasonName(Reason), Reason, Status);
      }
      const bool bTightened = Lines.ContainsByPredicate(
          [](const FString &L) { return L.Contains(TightenTag); });
      Report += bTightened ? TEXT("Garrote: ja apertado\n")
                           : TEXT("Garrote: antes do aperto\n");
      // Os sinais de vida vão numa linha só, para não esconder os passos
      TArray<FString> Steps;
      FString Alive;
      for (const FString &Line : Lines) {
        if (Line.StartsWith(TEXT("quadro ")) || Line.StartsWith(TEXT("vivo "))) {
          Alive = Line;
        } else {
          Steps.Add(Line);
        }
      }
      Report += TEXT("Ultimos passos:\n");
      for (int32 i = FMath::Max(0, Steps.Num() - 7); i < Steps.Num(); ++i) {
        Report += Steps[i] + TEXT("\n");
      }
      if (!Alive.IsEmpty()) {
        Report += TEXT("Sinal de vida: ") + Alive + TEXT("\n");
      }
      FFileHelper::SaveStringToFile(
          Report, *ReportPath(),
          FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
    }
  }
  IFileManager::Get().Delete(*TrailPath(), false, true, true);

  if (FFileHelper::LoadFileToString(CrashReport, *ReportPath())) {
    // No editor as veias seguem ligadas; parar o PIE não é uma falha
    bVeinsDisabled =
        !GIsEditor && CrashReport.Contains(TEXT("Garrote: ja apertado"));
  }
}

} // namespace

void VidaCrashTrail::Mark(const FString &Step) {
  LoadPreviousRun();

  const FPlatformMemoryStats Memory = FPlatformMemory::GetStats();
  const double Now = FPlatformTime::Seconds();
  Append(FString::Printf(
      TEXT("%s [livre %llu MB, app %llu MB]"), *Step,
      static_cast<uint64>(Memory.AvailablePhysical / (1024 * 1024)),
      static_cast<uint64>(Memory.UsedPhysical / (1024 * 1024))));
  bArmed = true;
  LastMarkTime = Now;

  // Primeiro aperto: passa a registrar que o app segue vivo quadro a quadro
  if (FramesAfterTighten < 0 && Step.Contains(TightenTag)) {
    FramesAfterTighten = 0;
    TightenTime = Now;
    NextAliveMark = 1.0;
  }
}

bool VidaCrashTrail::IsVeinPaintDisabled() {
  LoadPreviousRun();
  return bVeinsDisabled;
}

bool UVidaCrashTrailSubsystem::DoesSupportWorldType(
    const EWorldType::Type WorldType) const {
  return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UVidaCrashTrailSubsystem::GetStatId() const {
  RETURN_QUICK_DECLARE_CYCLE_STAT(UVidaCrashTrailSubsystem,
                                  STATGROUP_Tickables);
}

void UVidaCrashTrailSubsystem::Tick(float DeltaTime) {
  Super::Tick(DeltaTime);
  LoadPreviousRun();

  WorldSeconds += DeltaTime;
  // Espera o rastreamento da cabeça antes de posicionar o aviso
  if (!bPanelShown && WorldSeconds > 4.0f) {
    bPanelShown = true;
    ShowPanel();
  }

  if (Panel && WorldSeconds > (CrashReport.IsEmpty() ? 14.0f : 90.0f)) {
    Panel->Destroy();
    Panel = nullptr;
  }
  if (Panel) {
    PlacePanel(DeltaTime);
  }

  const double Now = FPlatformTime::Seconds();
  if (FramesAfterTighten >= 0 && FramesAfterTighten < 5) {
    ++FramesAfterTighten;
    VidaCrashTrail::Mark(
        FString::Printf(TEXT("quadro %d apos aperto"), FramesAfterTighten));
  } else if (FramesAfterTighten >= 5 && NextAliveMark <= 10.0 &&
             Now - TightenTime >= NextAliveMark) {
    VidaCrashTrail::Mark(
        FString::Printf(TEXT("vivo %.0f s apos aperto"), NextAliveMark));
    NextAliveMark += 1.0;
  }

  if (bArmed && Now - LastMarkTime > SafeSeconds) {
    Append(DoneLine);
    bArmed = false;
  }
}

void UVidaCrashTrailSubsystem::PlacePanel(float DeltaTime) {
  APlayerCameraManager *Camera =
      UGameplayStatics::GetPlayerCameraManager(GetWorld(), 0);
  if (!Camera || !Panel) {
    return;
  }
  const FVector Eye = Camera->GetCameraLocation();
  FVector Forward = Camera->GetCameraRotation().Vector().GetSafeNormal2D();
  if (Forward.IsNearlyZero()) {
    Forward = FVector::ForwardVector;
  }
  // Perto o bastante para não ficar atrás da parede ou dos móveis
  const FVector Target = Eye + Forward * 75.0f + FVector(0.0f, 0.0f, 6.0f);
  const FVector Location =
      DeltaTime > 0.0f ? FMath::VInterpTo(Panel->GetActorLocation(), Target,
                                          DeltaTime, 2.5f)
                       : Target;
  Panel->SetActorLocationAndRotation(
      Location, (Eye - Location).GetSafeNormal2D().Rotation());
}

void UVidaCrashTrailSubsystem::ShowPanel() {
  UWorld *World = GetWorld();
  if (!World) {
    return;
  }
  Panel = World->SpawnActor<ATextRenderActor>(FVector::ZeroVector,
                                              FRotator::ZeroRotator);
  if (!Panel) {
    return;
  }
  UTextRenderComponent *Text = Panel->GetTextRender();
  Text->SetMobility(EComponentMobility::Movable);
  Text->SetHorizontalAlignment(EHTA_Center);
  Text->SetVerticalAlignment(EVRTA_TextCenter);
  Text->SetWorldSize(CrashReport.IsEmpty() ? 3.6f : 2.5f);
  // Cores escuras: a parede atrás é quase branca
  Text->SetTextRenderColor(CrashReport.IsEmpty() ? FColor(0, 70, 200)
                                                 : FColor(170, 0, 0));
  FString Message = TEXT("APK DE DIAGNOSTICO");
  if (!CrashReport.IsEmpty()) {
    Message = CrashReport;
    if (bVeinsDisabled) {
      Message += TEXT("Veias na pele: DESLIGADAS\n");
    }
    Message += TEXT("Tire um print desta tela");
  }
  Text->SetText(FText::FromString(Message));
  PlacePanel(0.0f);
  UE_LOG(LogTemp, Warning, TEXT("VidaCrashTrail: aviso em %s"),
         *Panel->GetActorLocation().ToString());
}

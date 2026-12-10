#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "VidaCrashTrail.generated.h"

class ATextRenderActor;

/**
 * Diagnóstico temporário do fechamento no garrote.
 * Grava em Saved/VidaTrail.txt cada passo antes de executá-lo; se o app fechar,
 * a abertura seguinte mostra onde parou e deixa de desenhar as veias.
 */
namespace VidaCrashTrail {
void Mark(const FString &Step);
bool IsVeinPaintDisabled();
} // namespace VidaCrashTrail

UCLASS()
class MEDICALGESTURELIB_API UVidaCrashTrailSubsystem
    : public UTickableWorldSubsystem {
  GENERATED_BODY()

public:
  virtual void Tick(float DeltaTime) override;
  virtual TStatId GetStatId() const override;

protected:
  virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
  void ShowPanel();
  void PlacePanel(float DeltaTime);

  UPROPERTY(Transient)
  TObjectPtr<ATextRenderActor> Panel;

  float WorldSeconds = 0.0f;
  bool bPanelShown = false;
};

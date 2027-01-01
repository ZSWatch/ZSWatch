# Överlämning till Codex – batterihantering i ZSWatch

Fortsätt arbetet på `fix/battery-estimates` på datorn med inkopplad hårdvara.
Läs [AGENTS.md](AGENTS.md) och granska batteriändringarna med
`git show 8bd98b8e`. Bygg och testa firmware på den anslutna enheten.
Rätta de fel du kan verifiera.

**Den här filen är tillfällig.** Ta bort `BATTERY_HANDOVER.md` när du har
slutfört överlämningsuppgifterna och dokumenterat resultaten. Se sista avsnittet.

## Bakgrund och åtgärdade fel

Time to Full (TTF) fungerade inte. Granskningen visade även fel som påverkade
Time to Empty (TTE), batteriprocenten (SOC) och visningen i klockan.

- Zephyr och Nordic Fuel Gauge använder motsatta tecken för strömmen.
  Firmware vänder nu tecknet vid initiering och löpande beräkning.
- Biblioteket fick tidigare varken laddström eller termineringsström.
  Båda hämtas nu från devicetree, för närvarande 200 mA respektive 20 mA.
- När batteritermistorn var avstängd kunde spänningen tolkas som temperatur.
  På dessa kort används nu laddkretsens temperatur, märkt `PMIC temp` i shell.
- VBUS och laddstatus läses tillsammans. Koden hanterar förladdning
  (trickle), konstant ström (CC), VBUS-begränsad CC, konstant spänning (CV)
  och avslutad laddning.
- Shell visade sekunder som minuter och kunde påverka prognosen genom att
  köra en extra mätning. Kommandot `battery` läser nu senaste publicerade prov.
- Urtavlan kunde prioritera TTE under laddning. Batteriappen, urtavlans
  rullgardinsmeny, batterirutan och shell väljer nu samma tidsprognos och
  hanterar ogiltiga värden som NaN.
- Batteriprocent och spänning uppdateras vid varje prov och när skärmen väcks.
  Historiken sparas fortfarande var 15:e minut. Regulatorernas börvärden
  hämtas från kortets konfiguration.
- Ett misslyckat första mätförsök kunde utlösa avstängning med oinitierad
  spänning. Kort utan PMIC kunde publicera oinitierade laddvärden. På äldre
  kort kunde spänningsdelaren lämnas på efter ADC-fel.

## Batteriprofilen

Jag kommer själv att profilera det nya batteriet i nästa steg. Behåll
[LD403533-profilen](app/src/fuel_gauge/ld403533.inc) tills vidare och ändra
inga fysiska laddningsgränser. Nuvarande ZSWatch och WatchDK är konfigurerade
för 4,2 V. Äldre v5 använde 4,4 V.

Verifiera först att biblioteket levererar giltiga prognoser och att de visas
korrekt. Redovisa prognosernas träffsäkerhet separat. Spara jämförbara
mätvärden så att vi kan upprepa försöket med den nya profilen.

## Tidigare verifiering

På Windows passerade 22 lokala C-testfall med simulerade Zephyr- och
Nordic-anrop samt separata tester av UI, shell och ADC. Dokumentationsbygget,
AStyle och `git diff --check` passerade. De tillfälliga Windows-testerna är
inte incheckade. Ett regressionstest för native_sim finns i
[test_native_app.py](app/pytest/test_native_app.py).

Fullständigt NCS-bygge, native_sim och körning med Nordics verkliga
batteribibliotek på hårdvara återstår.

## Arbetsgång på den andra datorn

1. Identifiera ansluten enhet, kortrevision och rätt byggmål. Kontrollera
   nRF-miljön enligt `AGENTS.md`. Bygg firmware och redovisa varningar samt
   användning av flash och RAM. Jämför med föregående version om möjligt.
2. Granska [zsw_pmic.c](app/src/fuel_gauge/zsw_pmic.c) mot den SDK-version
   som är låst i `app/west.yml`. Kontrollera strömriktning, enheter,
   laddningsparametrar, tidsintervall och tillståndsövergångar.
3. Bygg native_sim i testläge enligt `AGENTS.md` om miljön tillåter det.
   Kör regressionstestet nedan och kontrollera batteriappen visuellt.
4. Verifiera att rätt firmware körs på kortet. Fråga innan du använder
   `--erase`, kör recover, raderar data eller ändrar befintliga
   Bluetooth-parningar.
5. Följ [testplanen för hårdvara](app/pytest/bench/README.md#check-battery-estimates-on-hardware)
   med det riktiga batteriet. Kontrollera att enheten i `devices_local.yaml`
   eller `devices.yaml` matchar kortet. Använd en redan parad dator.

Kör simulatorns regressionstest från projektroten efter bygget.

```bash
source .venv/bin/activate
cd app/pytest
pytest test_native_app.py::TestNativeSim::test_battery_estimates -s
```

Läs ett verkligt batteriprov från `app/pytest` med aktiv testmiljö.
Byt ut `bench-zswatch` om enheten har ett annat namn.

```bash
python -m bench.ble --device bench-zswatch shell battery
```

**Undvik hårdvarutesterna i pytest under en pågående laddcykel.** Deras
fixtures kan starta om enheten via J-Link även med `--skip-flash`.
USB kan tillföra laddspänning. Använd BLE för att mäta på batteridrift.
SMP och en aktiv BLE-anslutning kan påverka strömförbrukningen.

## Mätningar och förväntat beteende

Logga tidsstämplade prover med minst tio sekunders mellanrum. Anteckna
kort, firmwareversion, batteri, profil, spänning, ström, temperatur, SOC,
VBUS, laddfas, TTF och TTE. Spara tillfälliga loggar i `.agent_tools/`.

| Test | Kontrollera |
|---|---|
| Uppstart utan respektive med laddare | Rätt VBUS och laddfas från första giltiga provet. |
| Normal urladdning | Negativ ström i shell. Endast TTE kan visas. |
| Inkoppling och laddning i CC och CV | Positiv ström under laddning. TTE försvinner och TTF visas när biblioteket har en prognos. |
| Fulladdat med kabeln kvar | Status `Done`, VBUS ansluten, laddning av och båda tiderna visar streck i shell. |
| Urkoppling | Laddsymbol och TTF försvinner. TTE kan behöva flera prover för att återkomma. |
| Skärm av och på samt längre inaktivitet | Aktuella värden efter uppvaknande och fortsatt historik med 15 minuters intervall. |

Jämför batteriappen, urtavlans rullgardinsmeny, batterirutan och shell för
samma prov. Kontrollera att inga NaN, negativa tider eller missvisande
nollminutersvärden visas. Jämför beräknad tidpunkt för full laddning med
den faktiska övergången till `Done`.

Om TTF eller TTE fortsätter att utebli, lägg till tillfällig diagnostik i
`zsw_pmic.c`. Logga mätvärden, råa prognoser, tidsdelta, tillståndsbyten och
returkoder. Fastställ orsaken innan du inför en alternativ beräkning.
Bedöm också om kompensation för viloström och sparat batterimätartillstånd
över omstarter skulle förbättra precisionen.

## Avslut och borttagning

Rapportera vad som verifierats på hårdvara, vilka fel som kvarstår, vilka
ändringar du gjort och vad som behöver testas igen med den nya profilen.
Behåll bestående testinstruktioner i `app/pytest/bench/README.md`.

**Ta därefter bort `BATTERY_HANDOVER.md` från branchen och inkludera
borttagningen i en commit innan arbetet går vidare till en PR.** Om testerna
måste pausas, behåll filen tills överlämningen är slutförd.

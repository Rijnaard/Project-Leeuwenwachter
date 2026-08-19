#include <Arduino.h>
#include <Wire.h>
#include <U8g2lib.h>
#include <Adafruit_NeoPixel.h>
#include <DFRobotDFPlayerMini.h>

#define LED_PIN   18
#define LED_COUNT 10
#define CODE_LED_START 2                        
// =====================================================
// HARDWARE PINNEN
// =====================================================
// GPIO18 : WS2812B datalijn
//          LED 0 = linkeroog
//          LED 1 = rechteroog
//          LED 2 t/m 9 = code-LEDs
//          Bij CODEWOORD "LEEUWEN" worden LED 2 t/m 8 gebruikt
//          LED 9 blijft daarbij reserve
//
// GPIO17 : UART RX - communicatie DFPlayer
// GPIO16 : UART TX - communicatie DFPlayer
// GPIO34 : analoge ingang piezosensor
// GPIO26 : reedcontact
// GPIO32 : petlingdetectie
// GPIO25 : MOSFET-aansturing solenoid
// =====================================================
#define DF_RX 17
#define DF_TX 16
#define PIEZO_PIN 34
#define REED_PIN 26
#define PETLING_PIN 32
#define SOLENOID_PIN 25
// =====================================================
// TIJDEN EN DREMPELWAARDEN
// Alle tijden zijn in milliseconden.
// Deze waarden kunnen later bij het testen van de echte
// hardware nog worden aangepast.
// =====================================================
#define PIEZO_DREMPEL 500
// Minimale analoge waarde waarbij een klop als geldig
// wordt gezien. Definitieve waarde bepalen met echte sensor.

#define KLOP_WACHTTIJD 250
// Minimale tijd tussen twee geldige kloppen.
// Voorkomt dat één klop meerdere keren wordt geteld.

#define GROEP_PAUZE 1200
// Pauze waarna bij letters vanaf waarde 10 de tweede
// klopgroep mag beginnen.

#define LETTER_PAUZE 2500
// Pauze waarmee wordt bepaald dat de invoer van één
// volledige letter klaar is.

#define SOLENOID_OPEN_TIJD 3000
// Tijd dat de solenoid wordt bekrachtigd om de petling
// vrij te geven.

#define FOUT_LED_TIJD 300
// Tijd dat de rode foutindicatie zichtbaar blijft.

#define PETLING_STABIEL_TIJD 500
// De petlingstatus moet minimaal deze tijd stabiel zijn
// voordat aanwezig/afwezig als betrouwbaar wordt gezien.

#define PETLING_VAL_TIMEOUT 5000
// Maximale wachttijd na ontgrendelen waarbinnen de petling
// moet zijn gevallen. Anders volgt een foutmelding.
// =====================================================
// TIJDREGISTRATIES
// Deze variabelen bewaren tijdstippen uit millis().
// Daarmee kunnen we tijd meten zonder de interne klok
// of een RTC nodig te hebben.
// =====================================================

unsigned long laatsteKlopTijd = 0;
// Tijdstip waarop de laatste geldige klop werd gedetecteerd.
// Wordt gebruikt voor klopafstand, groepspauze en letterpauze.

unsigned long petlingAfwezigSinds = 0;
// Tijdstip waarop voor het eerst werd gezien dat de petling
// niet meer aanwezig is. Hiermee controleren we of deze
// toestand lang genoeg stabiel blijft.

unsigned long petlingAanwezigSinds = 0;
// Tijdstip waarop de petling na het vallen weer wordt
// gedetecteerd. Hiermee controleren we of hij werkelijk
// stabiel is teruggeplaatst.

unsigned long ontgrendelTijd = 0;
// Tijdstip waarop de solenoid na het ontgrendelen weer
// is uitgeschakeld. Vanaf dit moment controleren we of
// de petling binnen PETLING_VAL_TIMEOUT is gevallen.

// =====================================================
// KLOPTELLERS EN TOESTANDSVLAGGEN
// Hiermee onthoudt de Leeuwenwachter wat de cacher heeft
// ingevoerd en in welke toestand het systeem zich bevindt.
// =====================================================

int tikkenGroep1 = 0;
// Aantal gedetecteerde kloppen in de eerste klopgroep.

int tikkenGroep2 = 0;
// Aantal gedetecteerde kloppen in de tweede klopgroep.
// Wordt gebruikt voor letters met een waarde vanaf 10.

bool tweedeGroep = false;
// true = invoer van de tweede klopgroep is begonnen.

bool invoerActief = false;
// true = de cacher is bezig met het invoeren van een letter.

bool ontgrendeld = false;
// true = het volledige codewoord is correct ingevoerd
// en de ontgrendelprocedure is gestart.

bool petlingGevallen = false;
// true = na ontgrendeling is betrouwbaar vastgesteld
// dat de petling niet meer op zijn plaats zit.

bool petlingTerugGeplaatst = false;
// true = na het vallen is de petling weer stabiel
// op zijn plaats gedetecteerd.

bool petlingAanwezigBijStart = false;
// Wordt tijdens setup gecontroleerd.
// true = de petling was aanwezig toen het systeem opstartte.
// false = invoer van de code wordt geblokkeerd.

bool dfPlayerBeschikbaar = false;
// true = communicatie met de DFPlayer Mini is gelukt.
// Bij false blijft de cache werken, maar zonder geluid.

// =====================================================
// KLEUREN LEEUWENOGEN
// Bij iedere opstart krijgen beide ogen verschillende
// willekeurige kleuren. Deze variabelen bewaren die kleuren,
// zodat ze na een lichteffect weer hersteld kunnen worden.
// =====================================================
uint32_t oogKleur1;
uint32_t oogKleur2;
// =====================================================
// CODEWOORD
// Het codewoord wordt hier op één plaats ingesteld.
// De software bepaalt automatisch hoeveel letters het woord
// bevat en hoeveel code-LEDs daarvoor nodig zijn.
// =====================================================

const char CODEWOORD[] = "LEEUWEN";
// Het woord dat de cacher moet invoeren.
// Alleen hoofdletters A t/m Z gebruiken.

const int AANTAL_LETTERS = sizeof(CODEWOORD) - 1;
// Bepaalt automatisch het aantal letters van CODEWOORD.
// De -1 is nodig omdat een tekststring intern eindigt
// met een extra afsluitteken: '\0'.

static_assert(AANTAL_LETTERS <= (LED_COUNT - CODE_LED_START),
              "FOUT: CODEWOORD is langer dan het aantal beschikbare code-LEDs");
// Controle tijdens het compileren.
// Als het codewoord meer letters heeft dan beschikbare
// code-LEDs, stopt de compilatie met bovenstaande foutmelding.

// =====================================================
// GELUIDEN DFPLAYER MINI
// De nummers verwijzen naar MP3-bestanden op de SD-kaart.
// Door alleen de audiobestanden te vervangen kan later
// een ander thema worden gebruikt zonder de softwarelogica
// te wijzigen.
// =====================================================

#define SOUND_OPSTART      1   // Opstartgeluid / leeuwengebrul
#define SOUND_FOUT         2   // Foute invoer
#define SOUND_LETTER_GOED  3   // Eén letter correct
#define SOUND_CODE_GOED    4   // Volledig codewoord correct
#define SOUND_OPENEN       5   // Petling wordt vrijgegeven
#define SOUND_BEDANKT      6   // Petling correct teruggeplaatst

int huidigeLetter = 0;

// Index van de letter die momenteel moet worden ingevoerd.
// 0 = eerste letter van CODEWOORD.
// Wordt na iedere correcte letter met 1 verhoogd.
// =============================================================================================
// =====================================================
// HARDWARE-OBJECTEN
// Hier worden de software-objecten aangemaakt waarmee
// de ESP32 de DFPlayer Mini en WS2812B-leds bestuurt.
// =====================================================

HardwareSerial dfSerial(2);
// Gebruikt hardware-UART 2 van de ESP32 voor communicatie
// met de DFPlayer Mini.
// De RX- en TX-pinnen worden later in setup() ingesteld.

DFRobotDFPlayerMini dfPlayer;
// Maakt het DFPlayer-object aan waarmee MP3-bestanden
// kunnen worden gestart en het volume kan worden ingesteld.

Adafruit_NeoPixel leds(LED_COUNT, LED_PIN, NEO_GRB + NEO_KHZ800);
// Maakt de WS2812B-ledstrip aan:
// LED_COUNT = totaal aantal leds
// LED_PIN   = GPIO waarop de datalijn is aangesloten
// NEO_GRB   = kleurvolgorde van de WS2812B
// NEO_KHZ800 = communicatiesnelheid van de WS2812B

// =====================================================
// OLED-DISPLAY
// 1.3" SH1106 - 128x64 pixels - I2C
//
// ESP32 GPIO21 = SDA
// ESP32 GPIO22 = SCL
// =====================================================

U8G2_SH1106_128X64_NONAME_F_HW_I2C u8g2(
    U8G2_R0,          // Normale schermrotatie
    U8X8_PIN_NONE,    // OLED heeft geen aparte resetpin
    22,               // SCL
    21                // SDA
);

// =====================================================
// FUNCTIE: speelGeluid
// Speelt een geluidsbestand af via de DFPlayer Mini.
//
// nummer = nummer van het MP3-bestand op de SD-kaart.
//
// Als de DFPlayer tijdens setup() niet beschikbaar bleek,
// wordt het geluid overgeslagen. De rest van de
// Leeuwenwachter blijft dan gewoon functioneren.
// =====================================================

void speelGeluid(int nummer)
{
    if (dfPlayerBeschikbaar)
    {
        dfPlayer.play(nummer);
    }
    else
    {
        Serial.print("Geluid overgeslagen - DFPlayer niet beschikbaar. Nummer: ");
        Serial.println(nummer);
    }
}

// =====================================================
// FUNCTIE: toonVoortgang
// Toont de voortgang van het codewoord op het OLED.
//
// Correct ingevoerde letters worden zichtbaar.
// Nog niet ingevoerde letters worden als punten getoond.
//
// Voorbeeld na drie correcte letters van LEEUWEN:
//
// CODEWOORD
// LEE....
// GOED - ga verder
//
// melding = tekst die op de onderste regel van het OLED
// wordt weergegeven.

void toonVoortgang(const char* melding)
{
// Tijdelijke tekstbuffer voor maximaal 8 letters
// plus het afsluitteken '\0'.

    char voortgang[9];
// Bouw de tekst voor het OLED letter voor letter op.

    for (int i = 0; i < AANTAL_LETTERS; i++)
    {
        if (i < huidigeLetter)
        {
            voortgang[i] = CODEWOORD[i];
        }
        else
        {
            voortgang[i] = '.';
        }
    }
// Iedere C/C++ tekststring moet eindigen met '\0'.
    voortgang[AANTAL_LETTERS] = '\0';
// Klein goed leesbaar lettertype instellen
    u8g2.clearBuffer();
// Klein goed leesbaar lettertype instellen.   
    u8g2.setFont(u8g2_font_6x12_tf);
// Drie regels op het OLED plaatsen.
    u8g2.drawStr(0, 14, "CODEWOORD");
    u8g2.drawStr(0, 34, voortgang);
    u8g2.drawStr(0, 54, melding);
// De complete geheugenbuffer naar het OLED sturen.
    u8g2.sendBuffer();
}

// =====================================================
// FUNCTIE: foutHuidigeLetter
//
// Wordt aangeroepen zodra tijdens het kloppen al duidelijk
// is dat de invoer van de huidige letter niet meer correct
// kan worden.
//
// Wat gebeurt er:
// - foutgeluid wordt afgespeeld
// - OLED toont "LETTER OPNIEUW"
// - ogen en nog niet gebruikte code-LEDs knipperen 3x rood
// - ogen krijgen daarna hun oorspronkelijke kleuren terug
// - alleen de invoer van de huidige letter wordt gewist
// - eerder correct ingevoerde letters blijven behouden

void foutHuidigeLetter()
{
    Serial.println("ONGELDIGE INVOER - LETTER OPNIEUW");

    speelGeluid(SOUND_FOUT);
 
    toonVoortgang("LETTER OPNIEUW");

    // Ogen + nog niet gebruikte code-LEDs 3x rood laten knipperen
    for (int knipper = 0; knipper < 3; knipper++)
    {
        leds.setPixelColor(0, leds.Color(255, 0, 0));
        leds.setPixelColor(1, leds.Color(255, 0, 0));

        for (int i = CODE_LED_START + huidigeLetter; i < LED_COUNT; i++)
        {
            leds.setPixelColor(i, leds.Color(255, 0, 0));
        }

        leds.show();
        delay(250);

        // Ogen terug naar normale kleuren
        // Ogen terug naar de bij opstart gekozen kleuren
            leds.setPixelColor(0, oogKleur1);
            leds.setPixelColor(1, oogKleur2);

        // Huidige en volgende code-LEDs weer uit
        for (int i = CODE_LED_START + huidigeLetter; i < LED_COUNT; i++)
        {
            leds.setPixelColor(i, leds.Color(0, 0, 0));
        }
        leds.show();
        delay(250);
    }

// Alleen de foutieve huidige letter opnieuw laten beginnen.
// huidigeLetter wordt NIET teruggezet, zodat eerder correct
// ingevoerde letters behouden blijven.

    tikkenGroep1 = 0;
    tikkenGroep2 = 0;
    tweedeGroep = false;
    invoerActief = false;
    laatsteKlopTijd = 0;
}

// =====================================================
// SETUP
//
// Wordt één keer uitgevoerd wanneer de ESP32 opstart.
//
// Volgorde:
// 1. Solenoid onmiddellijk veilig UIT
// 2. Seriële monitor starten
// 3. OLED starten
// 4. WS2812B-leds en leeuwenogen starten
// 5. DFPlayer Mini starten
// 6. Piezosensor starten
// 7. Reedcontact starten
// 8. Petlingdetectie starten
// 9. Controleren of petling aanwezig is
// 10. Leeuwenwachter vrijgeven voor invoer
// =====================================================

void setup()
{
    
// =====================================================
// VEILIGE OPSTART SOLENOID
// GPIO25 direct als uitgang instellen en LOW maken.
// Hierdoor wordt voorkomen dat de solenoid tijdens het
// verdere opstarten onbedoeld wordt geactiveerd.
// =====================================================

    pinMode(SOLENOID_PIN, OUTPUT);
    digitalWrite(SOLENOID_PIN, LOW);

// =====================================================
// SERIELE MONITOR EN RANDOM GENERATOR
// Serial wordt gebruikt voor testen en foutzoeken.
// randomSeed zorgt ervoor dat de kleuren van de ogen
// bij iedere opstart willekeurig gekozen kunnen worden.
// =====================================================

    Serial.begin(115200);
    randomSeed(esp_random());
    delay(1000);

    Serial.println();
    Serial.println("==============================");
    Serial.println("PROJECT LEEUWENWACHTER");
    Serial.println("Firmware gestart");
    Serial.println("==============================");

    // OLED starten
    u8g2.begin();

    // Tekst op OLED
    u8g2.clearBuffer();
    u8g2.setFont(u8g2_font_6x12_tf);
    u8g2.drawStr(0, 18, "PROJECT");
    u8g2.drawStr(0, 34, "LEEUWENWACHTER");
    u8g2.drawStr(0, 54, "Firmware gestart");

    u8g2.sendBuffer();
 delay(1500);

    
    // WS2812B starten
leds.begin();
leds.clear();


// Ogen: LED 0 en LED 1 krijgen verschillende random kleuren
uint32_t oogKleuren[] =
{
    leds.Color(255, 0, 0),     // rood
    leds.Color(0, 255, 0),     // groen
    leds.Color(0, 0, 255),     // blauw
    leds.Color(255, 255, 0),   // geel
    leds.Color(255, 0, 255),   // paars
    leds.Color(0, 255, 255),   // cyaan
    leds.Color(255, 80, 0)     // oranje
};

int oog1 = random(0, 7);
int oog2;

do
{
    oog2 = random(0, 7);
}
while (oog2 == oog1);

oogKleur1 = oogKleuren[oog1];
oogKleur2 = oogKleuren[oog2];

leds.setPixelColor(0, oogKleur1);
leds.setPixelColor(1, oogKleur2);

// LED 2 t/m 9 blijven uit
leds.show();

Serial.println("WS2812B gestart: 2 ogen actief");

// DFPlayer Mini starten
dfSerial.begin(9600, SERIAL_8N1, DF_RX, DF_TX);

if (dfPlayer.begin(dfSerial))
{
    Serial.println("DFPlayer Mini gestart");
    dfPlayerBeschikbaar = true;

    dfPlayer.volume(15);                                 // Volume 0 t/m 30
    dfPlayer.play(SOUND_OPSTART);
    Serial.println("Opstartgeluid gestart");
}
else
{
    Serial.println("DFPlayer Mini nog niet beschikbaar");
}
pinMode(PIEZO_PIN, INPUT);
Serial.println("Piezosensor gestart op GPIO34");

pinMode(REED_PIN, INPUT_PULLUP);
Serial.println("Reed-contact gestart op GPIO26");

pinMode(PETLING_PIN, INPUT_PULLUP);
Serial.println("Petling-detectie gestart op GPIO32");
petlingAanwezigBijStart = (digitalRead(PETLING_PIN) == LOW);

if (petlingAanwezigBijStart)
{
    Serial.println("Opstartcontrole: petling aanwezig");
}
else
{
    Serial.println("Opstartcontrole: PETLING ONTBREEKT");
    toonVoortgang("PETLING ONTBREEKT");
}

//pinMode(SOLENOID_PIN, OUTPUT);
//digitalWrite(SOLENOID_PIN, LOW);

Serial.println("Solenoid-uitgang gestart op GPIO25");


if (petlingAanwezigBijStart)
 {
    toonVoortgang("Tik de eerste letter");
    Serial.println("Leeuwenwachter klaar voor invoer");
 }
else
 {
    toonVoortgang("PETLING ONTBREEKT");
    Serial.println("Leeuwenwachter geblokkeerd: petling ontbreekt");
 }

}
 
// =====================================================
// LOOP - HOOFDPROGRAMMA
//
// Wordt continu herhaald zolang de ESP32 actief is.
//
// In deze loop worden achtereenvolgens:
// - de piezosensor gecontroleerd op kloppen
// - de klopgroepen verwerkt
// - de ingevoerde letter gecontroleerd
// - correcte letters en het codewoord afgehandeld
// - het reedcontact gecontroleerd
// - de petlingstatus gecontroleerd
// - vallen en terugplaatsen van de petling bewaakt
// =====================================================
void loop()
{
    int piezoWaarde = analogRead(PIEZO_PIN);

    Serial.print("Piezo: ");
    Serial.println(piezoWaarde);

    // =====================================================
    // KLOPDETECTIE
    //
    // Een klop wordt alleen verwerkt wanneer:
    // - het codewoord nog niet volledig is ingevoerd
    // - de petling bij het opstarten aanwezig was
    // - de piezowaarde boven de ingestelde drempel komt
    // - voldoende tijd sinds de vorige geldige klop is verstreken
    //
    // KLOP_WACHTTIJD voorkomt dat één fysieke klop door
    // natrillen van de piezosensor meerdere keren wordt geteld.
    // =====================================================
if (!ontgrendeld &&
    petlingAanwezigBijStart &&
    piezoWaarde > PIEZO_DREMPEL &&
    millis() - laatsteKlopTijd > KLOP_WACHTTIJD)

{ 
    
  
    // Er zijn maximaal twee klopgroepen toegestaan.
    // Nieuwe tik na een tweede groepspauze = ongeldige invoer.
    if (tweedeGroep && tikkenGroep2 > 0 &&
        millis() - laatsteKlopTijd > GROEP_PAUZE)
{
    foutHuidigeLetter();
    return;
}
  
    // Geldige klop registreren.
    // Het tijdstip wordt opgeslagen voor het bepalen van
    // groepspauzes en het einde van de huidige letter.
    // invoerActief geeft aan dat een letterinvoer bezig is.

    laatsteKlopTijd = millis();
    invoerActief = true;

    // Als de tweede klopgroep al is gestart, wordt deze
    // nieuwe klop bij tikkenGroep2 opgeteld.
    // Anders hoort de klop nog bij de eerste groep.

    if (tweedeGroep)
{
    tikkenGroep2++;
  
// Bepaal de alfabetwaarde van de huidige letter:
// A = 1, B = 2, C = 3 ... Z = 26.
int verwachteWaardeTik = CODEWOORD[huidigeLetter] - 'A' + 1;

// Bij een letter vanaf 10 bevat de tweede klopgroep
// het laatste cijfer van de alfabetwaarde.
// Voorbeeld: L = 12 -> groep 1 = 1, groep 2 = 2.


int verwachteTweedeGroep = verwachteWaardeTik % 10;

// Een laatste cijfer 0 wordt als 10 kloppen ingevoerd.
// Voorbeeld: T = 20 -> groep 1 = 2, groep 2 = 10.

if (verwachteTweedeGroep == 0)
{
    verwachteTweedeGroep = 10;
}
// Zodra in de tweede groep meer kloppen zijn geteld
// dan voor de huidige letter mogelijk is, weten we
// direct dat de invoer fout is.

if (tikkenGroep2 > verwachteTweedeGroep)
{
    foutHuidigeLetter();
    return;
}
}
else
{
   
    // De tweede groep is nog niet gestart.
    // Deze klop hoort daarom bij de eerste klopgroep.
   
    tikkenGroep1++;

   int verwachteWaardeTik = CODEWOORD[huidigeLetter] - 'A' + 1;

// Controle van de eerste klopgroep.
//
// Letters A t/m I hebben waarde 1 t/m 9 en bestaan
// uit één klopgroep. Zodra er meer kloppen zijn dan
// de verwachte letterwaarde is de invoer direct fout.

    if (verwachteWaardeTik < 10 && tikkenGroep1 > verwachteWaardeTik)
    {
    foutHuidigeLetter();
    return;
    } 
// Letters J t/m Z hebben een waarde vanaf 10.
// De eerste klopgroep stelt het tiental voor en kan
// daarom maximaal 2 kloppen bevatten.

if (verwachteWaardeTik >= 10 && tikkenGroep1 > 2)
{
    foutHuidigeLetter();
    return;
}

if (verwachteWaardeTik < 10 && tikkenGroep1 > verwachteWaardeTik)
{
    foutHuidigeLetter();
    return;
}
}

    Serial.print("Tik gedetecteerd - groep 1: ");
    Serial.print(tikkenGroep1);
    Serial.print("  groep 2: ");
    Serial.println(tikkenGroep2);
} 

    // =====================================================
    // PAUZE EN LETTERAFRONDING
    //
    // Alleen uitvoeren wanneer er al minstens één geldige
    // klop voor de huidige letter is geregistreerd.
    // De tijd sinds de laatste klop bepaalt of:
    // - de tweede klopgroep moet beginnen
    // - of de volledige letter klaar is voor controle.
    // =====================================================

if (invoerActief)
{

// Bereken hoe lang het geleden is sinds de laatste klop. 
    unsigned long pauze = millis() - laatsteKlopTijd;

// Bepaal de alfabetwaarde van de huidige letter en
// controleer of daarvoor twee klopgroepen nodig zijn.
    int verwachteWaarde = CODEWOORD[huidigeLetter] - 'A' + 1;
    bool verwachtTweeGroepen = (verwachteWaarde >= 10);

// =====================================================
// START TWEEDE KLOPGROEP
//
// Bij letters met waarde 10 t/m 26 wordt na de
// GROEP_PAUZE gecontroleerd of de eerste klopgroep
// compleet is. Dit gebeurt voordat LETTER_PAUZE is
// verstreken, omdat die langere pauze het einde van
// de volledige letter aangeeft.
// =====================================================

if (verwachtTweeGroepen && !tweedeGroep &&
    pauze > GROEP_PAUZE && pauze < LETTER_PAUZE)

// Het tiental bepaalt het aantal kloppen in groep 1.
//Voorbeelden:
// L = 12 -> groep 1 = 1
// W = 23 -> groep 1 = 2
    {
      int verwachteEersteGroep = verwachteWaarde / 10;

// Groep 1 moet exact overeenkomen met het tiental.
// Zo niet, dan kan deze letter niet meer correct worden.     
      if (tikkenGroep1 != verwachteEersteGroep)
    {
    foutHuidigeLetter();
    return;
    }

// Eerste groep is correct.
// Vanaf nu worden nieuwe kloppen in groep 2 geteld.  
        tweedeGroep = true;
        Serial.println("Korte pauze: tweede groep gestart");
    }

// =====================================================
// EINDE LETTERINVOER
//
// Als LETTER_PAUZE is verstreken zonder nieuwe klop,
// beschouwen we de invoer van de huidige letter als
// voltooid en kan deze worden gecontroleerd.
// ===================================================== 

    if (pauze > LETTER_PAUZE)
    {
// Wanneer voor deze letter twee klopgroepen nodig zijn,
// maar groep 2 nooit is gestart, is de invoer ongeldig. 
       if (verwachtTweeGroepen && !tweedeGroep)
       {
          foutHuidigeLetter();
          return;
       }

// Bij een letter met twee klopgroepen controleren we nu
// of het aantal kloppen in groep 2 exact juist is.  

if (verwachtTweeGroepen)
{

    int verwachteTweedeGroep = verwachteWaarde % 10;
    // Het laatste cijfer van de alfabetwaarde bepaalt
    // normaal het aantal kloppen in groep 2.

    if (verwachteTweedeGroep == 0)
    {
        verwachteTweedeGroep = 10;
    }

    // als 10 kloppen ingevoerd, bijvoorbeeld T = 20.

// Het werkelijk getelde aantal kloppen moet exact
// overeenkomen met de verwachte tweede groep.

    if (tikkenGroep2 != verwachteTweedeGroep)
    {
        foutHuidigeLetter();
        return;
    }
}
    // =====================================================
    // KLOPGROEPEN OMZETTEN NAAR LETTERWAARDE
    //
    // De geregistreerde kloppen worden nu omgerekend naar
    // één alfabetwaarde waarmee de huidige letter van het
    // codewoord kan worden gecontroleerd.
    //
    // Voorbeelden:
    // 5        = E
    // 1 + 2    = 12 = L
    // 2 + 3    = 23 = W
    // =====================================================

int letterWaarde;
    // Bij twee klopgroepen vormt groep 1 het tiental
    // en groep 2 het laatste cijfer.

if (tweedeGroep)
{
    // Tien kloppen in groep 2 stellen het cijfer 0 voor.
    // Hierdoor kan bijvoorbeeld 2 + 10 worden omgerekend
    // naar alfabetwaarde 20 = T.

if (tikkenGroep2 == 10)
{
    tikkenGroep2 = 0;
}

    letterWaarde = (tikkenGroep1 * 10) + tikkenGroep2;
}
else
    // Bij letters A t/m I is er maar één klopgroep.
    // Het aantal kloppen is dan direct de alfabetwaarde.
{
    letterWaarde = tikkenGroep1;
}


Serial.print("Ingevoerde letterwaarde = ");
Serial.println(letterWaarde);

    // =====================================================
    // CONTROLE VAN DE INGEVOERDE LETTER
    //
    // Vergelijk de berekende letterwaarde met de
    // alfabetwaarde van de huidige letter in CODEWOORD.
    //
    // Bij een juiste waarde:
    // - wordt de bijbehorende code-LED groen
    // - klinkt het geluid voor een correcte letter
    // - gaat huidigeLetter één positie verder
    // =====================================================

if (letterWaarde == (CODEWOORD[huidigeLetter] - 'A' + 1))

{
    Serial.print("GOED - letter ");
    Serial.print(huidigeLetter + 1);
    Serial.print(" van ");
    Serial.println(AANTAL_LETTERS);
   
    leds.setPixelColor(CODE_LED_START + huidigeLetter, leds.Color(0, 255, 0));  // Hier wordt groene led gegeven bij goed antwoord
    leds.show();
    
    speelGeluid(SOUND_LETTER_GOED);

    delay(150);

    // Deze letter is correct afgerond.
    // Ga verder met de volgende letter van het codewoord.
    // =====================================================
    // VOLLEDIG CODEWOORD CORRECT
    //
    // Wanneer alle letters van CODEWOORD correct zijn
    // ingevoerd, wordt de ontgrendelprocedure één keer
    // uitgevoerd.
    //
    // ontgrendeld voorkomt dat deze procedure later
    // opnieuw kan worden gestart.
    // =====================================================
   huidigeLetter++;

if (huidigeLetter >= AANTAL_LETTERS && !ontgrendeld)
{
ontgrendeld = true;

    // Vanaf dit moment wordt geen nieuwe klopinvoer
    // meer geaccepteerd.
    Serial.print("COMPLETE CODE GOED: ");
    Serial.println(CODEWOORD);

    
    speelGeluid(SOUND_CODE_GOED);
    toonVoortgang("CODE GOED!");

// Succes-looplicht over alle gebruikte code-LEDs.
// AANTAL_LETTERS bepaalt automatisch hoeveel LEDs meedoen.

for (int ronde = 0; ronde < 3; ronde++)
{
    for (int i = 0; i < AANTAL_LETTERS; i++)
    {
 // Alle gebruikte code-LEDs uit

        for (int j = 0; j < AANTAL_LETTERS; j++)
        {
            leds.setPixelColor(CODE_LED_START + j, leds.Color(0, 0, 0));
        }

        // Eén LED groen aan
        leds.setPixelColor(CODE_LED_START + i, leds.Color(0, 255, 0));
        leds.show();

        delay(100);
    }

}  
 // Na het looplicht alle gebruikte code-LEDs groen laten branden
for (int i = 0; i < AANTAL_LETTERS; i++)
{
    leds.setPixelColor(CODE_LED_START + i, leds.Color(0, 255, 0));
}

leds.show();
delay(1500);
// =====================================================
// PETLING ONTGRENDELEN
//
// Het openingsgeluid wordt afgespeeld en de solenoid
// wordt bekrachtigd zodat de petling wordt vrijgegeven.
// =====================================================
speelGeluid(SOUND_OPENEN);

digitalWrite(SOLENOID_PIN, HIGH);
Serial.println("PETLING ONTGRENDELD");

// Houd de solenoid gedurende de ingestelde tijd actief.

delay(SOLENOID_OPEN_TIJD);
// Solenoid weer uitschakelen.
// Vanaf dit moment wordt bewaakt of de petling
// daadwerkelijk binnen PETLING_VAL_TIMEOUT valt.

digitalWrite(SOLENOID_PIN, LOW);
ontgrendelTijd = millis();

Serial.println("SOLENOID UIT");
    
}
else
// Het codewoord is nog niet compleet.
// Laat de cacher doorgaan met de volgende letter.
{
    toonVoortgang("GOED - ga verder");
}

}
else
{
    Serial.print("FOUT - verwacht waarde ");   
        // =====================================================
// FOUT INGEVOERDE LETTER
//
// De volledige letter is ingevoerd, maar de berekende
// letterwaarde komt niet overeen met de verwachte letter.
//
// De bijbehorende code-LED wordt kort rood, het
// foutgeluid wordt afgespeeld en dezelfde letter
// moet opnieuw worden ingevoerd.
// =====================================================

    Serial.println(CODEWOORD[huidigeLetter] - 'A' + 1);
// Rode fout-LED weer uitschakelen en de cacher
// op het OLED vragen dezelfde letter opnieuw te proberen.

     leds.setPixelColor(CODE_LED_START + huidigeLetter, leds.Color(255, 0, 0));
     leds.show();

     speelGeluid(SOUND_FOUT);
     
    delay(FOUT_LED_TIJD);
    
     

     leds.setPixelColor(CODE_LED_START + huidigeLetter, leds.Color(0, 0, 0));
     leds.show();
     toonVoortgang("FOUT - probeer opnieuw");
}

        Serial.print("Letter klaar - groep 1: ");
        Serial.print(tikkenGroep1);
        Serial.print("  groep 2: ");
        Serial.println(tikkenGroep2);
// Klopinvoer voorbereiden op de volgende poging.
// Bij een correcte letter is huidigeLetter al verhoogd.
// Bij een fout blijft huidigeLetter ongewijzigd, zodat
// dezelfde letter opnieuw moet worden ingevoerd.

        tikkenGroep1 = 0;
        tikkenGroep2 = 0;
        tweedeGroep = false;
        invoerActief = false;
    }
}
// =====================================================
// REEDCONTACT CONTROLEREN
//
// Lees de toestand van het reedcontact.
// Door INPUT_PULLUP geldt:
// LOW  = reedcontact actief
// HIGH = reedcontact niet actief
// =====================================================

    int reedStatus = digitalRead(REED_PIN);

    Serial.print("  Reed: ");
    Serial.println(reedStatus);
            if (reedStatus == LOW)
            {
            Serial.println("Reed-contact: ACTIEF");
    
            }
            else
            {
            Serial.println("Reed-contact: niet actief");
            }
     
// =====================================================
// PETLINGSTATUS CONTROLEREN
//
// Lees of de petling aanwezig is.
// Ook hier geldt door INPUT_PULLUP:
// LOW  = petling aanwezig
// HIGH = petling niet aanwezig
//
// Deze status wordt gebruikt om na ontgrendeling te
// bepalen of de petling is gevallen en later weer
// correct is teruggeplaatst.
// =====================================================

    int petlingStatus = digitalRead(PETLING_PIN);

    Serial.print("  Petling: ");
    Serial.println(petlingStatus);

// =====================================================
// PETLING AANWEZIG
//
// Zolang de petling aanwezig is, wordt de timer voor
// een mogelijke afwezigheid teruggezet.
//
// Wanneer de petling eerder al als gevallen is herkend,
// wordt vanaf hier gecontroleerd of hij weer lang genoeg
// stabiel aanwezig is om als teruggeplaatst te gelden.
// =====================================================       

        if (petlingStatus == LOW)
{
    Serial.println("Petling: AANWEZIG");
    petlingAfwezigSinds = 0;
    // De petling is eerder gevallen en wordt nu voor het
    // eerst weer gedetecteerd. Start de stabiliteitstimer.

if (petlingGevallen && petlingAanwezigSinds == 0)
{
    petlingAanwezigSinds = millis();
}
    // De petling geldt pas als correct teruggeplaatst wanneer:
    // - het systeem ontgrendeld is
    // - de petling eerder daadwerkelijk gevallen is
    // - terugplaatsen nog niet eerder bevestigd is
    // - hij minimaal PETLING_STABIEL_TIJD aanwezig blijft.

   if (ontgrendeld &&
    petlingGevallen &&
    !petlingTerugGeplaatst &&
    millis() - petlingAanwezigSinds >= PETLING_STABIEL_TIJD)

{
      // =====================================================
    // PETLING CORRECT TERUGGEPLAATST
    //
    // De petling is na het loggen weer stabiel aanwezig.
    // We registreren dit zodat de afsluitprocedure maar
    // één keer wordt uitgevoerd.
    // ===================================================== 
    petlingTerugGeplaatst = true;

    Serial.println("PETLING TERUGGEPLAATST");
    speelGeluid(SOUND_BEDANKT);
    toonVoortgang("BEDANKT VOOR HET LOGGEN!");

    // Afsluitend looplicht over de gebruikte code-LEDs
for (int i = 0; i < AANTAL_LETTERS; i++)
{
    // Alle code-LEDs uit
    for (int j = 0; j < AANTAL_LETTERS; j++)
    {
        leds.setPixelColor(CODE_LED_START + j, leds.Color(0, 0, 0));
    }

    // Eén LED groen aan
    leds.setPixelColor(CODE_LED_START + i, leds.Color(0, 255, 0));
    leds.show();

    delay(100);
}

// Na afloop alle code-LEDs uit
for (int i = 0; i < AANTAL_LETTERS; i++)
{
    leds.setPixelColor(CODE_LED_START + i, leds.Color(0, 0, 0));
}

leds.show();
} 
}
else
{
    // =====================================================
    // PETLING NIET AANWEZIG
    //
    // De sensor ziet de petling niet meer.
    // De timer voor terugplaatsen wordt daarom gewist.
    //
    // Als de Leeuwenwachter ontgrendeld is, controleren we
    // vervolgens of de petling lang genoeg afwezig blijft
    // om betrouwbaar als "gevallen" te worden beschouwd.
    // =====================================================

    Serial.println("Petling: NIET aanwezig");
    petlingAanwezigSinds = 0;
    
// Alleen na ontgrendeling en zolang het vallen nog niet
// bevestigd is, wordt de afwezigheid gecontroleerd.

    if (ontgrendeld && !petlingGevallen)
    {
          // Dit is de eerste meting waarbij de petling ontbreekt.
// Start daarom de stabiliteitstimer.

        if (petlingAfwezigSinds == 0)
        {
            petlingAfwezigSinds = millis();
        }

        if (millis() - petlingAfwezigSinds >= PETLING_STABIEL_TIJD)
        {

// Pas wanneer de petling minimaal PETLING_STABIEL_TIJD
// onafgebroken afwezig is, wordt het vallen bevestigd.
// Dit voorkomt een foutmelding door een korte storing
// of contactdender van de sensor.   

            petlingGevallen = true;

            Serial.println("PETLING IS GEVALLEN");
            toonVoortgang("PETLING VRIJ!");
        }
    }
}

// =====================================================
// CONTROLE: PETLING VALT NIET
//
// Na het uitschakelen van de solenoid moet de petling
// binnen PETLING_VAL_TIMEOUT daadwerkelijk vallen.
//
// Als dat niet gebeurt, wordt aangenomen dat de petling
// mechanisch geblokkeerd is of niet is vrijgekomen.
// =====================================================

if (ontgrendeld &&
    !petlingGevallen &&
    ontgrendelTijd > 0 &&
    millis() - ontgrendelTijd >= PETLING_VAL_TIMEOUT)
{

    Serial.println("FOUT: PETLING NIET GEVALLEN");
    toonVoortgang("PETLING GEBLOKKEERD");
    speelGeluid(SOUND_FOUT);
// Timer wissen zodat deze foutmelding niet iedere
// keer opnieuw in de loop wordt uitgevoerd.
    ontgrendelTijd = 0;
}

// Kleine vertraging om de hoofdloop rustig te laten
// draaien en onnodig veel seriële uitvoer te beperken.
    delay(100);
}
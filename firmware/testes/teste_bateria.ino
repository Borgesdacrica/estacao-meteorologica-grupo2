/*
  Ficheiro:  teste_bateria.ino
  Proposito: testar a medicao da tensao da bateria (potenciometro no Wokwi)
  Autores:   Rodrigo Borges, Jose Bras, Joao Segadaes (Grupo 2 - 121C)
  Data:      06/12/2026
  Versao:    1.0
*/

const int PINO_BATERIA = 35;            // ADC1 (funciona com o Wi-Fi ligado)
const float R1 = 100000.0;              // resistencia de cima do divisor (ohm)
const float R2 = 220000.0;              // resistencia de baixo do divisor (ohm)
const float V_REF = 3.3;                // tensao maxima do ADC (V)
const float LIMITE_FRACA = 3.4;         // abaixo disto: bateria fraca
const float LIMITE_CRITICA = 3.2;       // abaixo disto: so regista localmente
const unsigned long INTERVALO = 1000;
unsigned long ultimaLeitura = 0;

void setup() {
  Serial.begin(115200);
  analogReadResolution(12);             // valores de 0 a 4095
  Serial.println("Teste da medicao da bateria");
}

void loop() {
  if (millis() - ultimaLeitura >= INTERVALO) {
    ultimaLeitura = millis();

    int leitura = analogRead(PINO_BATERIA);
    float tensaoPino = leitura / 4095.0 * V_REF;          // tensao no pino
    float tensaoBateria = tensaoPino * (R1 + R2) / R2;    // desfaz o divisor

    Serial.print("ADC: ");
    Serial.print(leitura);
    Serial.print(" | Pino: ");
    Serial.print(tensaoPino, 2);
    Serial.print(" V | BAT: ");
    Serial.print(tensaoBateria, 2);
    Serial.print(" V -> ");

    if (tensaoBateria < LIMITE_CRITICA) {
      Serial.println("CRITICA (so regista localmente)");
    } else if (tensaoBateria < LIMITE_FRACA) {
      Serial.println("FRACA (mede de 30 em 30 min e avisa)");
    } else {
      Serial.println("NORMAL");
    }
  }
}

/*
  Ficheiro:  teste_rtc.ino
  Proposito: testar o relogio de tempo real (DS1307 no Wokwi)
  Autores:   Rodrigo Borges, Jose Bras, Joao Segadaes (Grupo 2 - 121C)
  Data:      06/12/2026
  Versao:    1.0
*/

#include <Wire.h>
#include "RTClib.h"

RTC_DS1307 relogio;
unsigned long ultimaLeitura = 0;
const unsigned long INTERVALO = 5000; // mostra a hora de 5 em 5 s

void setup() {
  Serial.begin(115200);
  Wire.begin(21, 22);

  if (!relogio.begin()) {
    Serial.println("ERRO: relogio nao encontrado");
    while (true) { delay(1000); }
  }
  Serial.println("Teste do relogio");
}

void loop() {
  if (millis() - ultimaLeitura >= INTERVALO) {
    ultimaLeitura = millis();
    DateTime agora = relogio.now();

    char texto[25];
    sprintf(texto, "%04d-%02d-%02d %02d:%02d:%02d",
            agora.year(), agora.month(), agora.day(),
            agora.hour(), agora.minute(), agora.second());
    Serial.print("HORA: ");
    Serial.println(texto);
  }
}

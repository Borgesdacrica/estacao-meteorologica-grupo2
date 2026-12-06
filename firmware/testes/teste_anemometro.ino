/*
  Ficheiro:  teste_anemometro.ino
  Proposito: testar a medicao da velocidade do vento (botao no Wokwi)
  Autores:   Rodrigo Borges, Jose Bras, Joao Segadaes (Grupo 2 - 121C)
  Data:      06/12/2026
  Versao:    1.0
*/

const int PINO_ANEMOMETRO = 26;
const float KMH_POR_HZ = 2.4;           // 1 impulso por segundo = 2,4 km/h
const unsigned long JANELA_MS = 10000;  // conta impulsos durante 10 s
const unsigned long DEBOUNCE_MS = 20;

unsigned long impulsos = 0;
unsigned long inicioJanela = 0;
int estadoEstavel = HIGH;
int ultimaLeitura = HIGH;
unsigned long instanteMudanca = 0;

void setup() {
  Serial.begin(115200);
  pinMode(PINO_ANEMOMETRO, INPUT_PULLUP);
  Serial.println("Teste do anemometro - janelas de 10 s");
  inicioJanela = millis();
}

void loop() {
  // Contagem de impulsos com debounce (igual ao pluviometro)
  int leitura = digitalRead(PINO_ANEMOMETRO);
  if (leitura != ultimaLeitura) {
    instanteMudanca = millis();
    ultimaLeitura = leitura;
  }
  if (millis() - instanteMudanca > DEBOUNCE_MS && leitura != estadoEstavel) {
    estadoEstavel = leitura;
    if (estadoEstavel == LOW) {
      impulsos++;
    }
  }

  // De 10 em 10 s calcula a velocidade e recomeca
  if (millis() - inicioJanela >= JANELA_MS) {
    float frequencia = impulsos / (JANELA_MS / 1000.0);   // impulsos por segundo
    float velocidade = frequencia * KMH_POR_HZ;

    Serial.print("IMPULSOS: ");
    Serial.print(impulsos);
    Serial.print(" em 10 s | VENTO: ");
    Serial.print(velocidade, 1);
    Serial.println(" km/h");

    impulsos = 0;
    inicioJanela = millis();
  }
}

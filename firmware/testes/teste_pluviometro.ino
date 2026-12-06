/*
  Ficheiro:  teste_pluviometro.ino
  Proposito: testar a contagem de impulsos do pluviometro (botao no Wokwi)
  Autores:   Rodrigo Borges, Jose Bras, Joao Segadaes (Grupo 2 - 121C)
  Data:      06/12/2026
  Versao:    1.1 - debounce por estado estavel (1 clique contava 2)
*/

const int PINO_PLUVIOMETRO = 27;
const float MM_POR_BASCULA = 0.28;      // cada basculacao = 0,28 mm de chuva
const unsigned long DEBOUNCE_MS = 50;   // o contacto tem de estar estavel 50 ms

unsigned long contagem = 0;
int estadoEstavel = HIGH;               // HIGH = botao solto (pull-up)
int ultimaLeitura = HIGH;
unsigned long instanteMudanca = 0;

void setup() {
  Serial.begin(115200);
  pinMode(PINO_PLUVIOMETRO, INPUT_PULLUP);
  Serial.println("Teste do pluviometro");
}

void loop() {
  int leitura = digitalRead(PINO_PLUVIOMETRO);

  // Sempre que o pino muda, recomeca a contar o tempo
  if (leitura != ultimaLeitura) {
    instanteMudanca = millis();
    ultimaLeitura = leitura;
  }

  // So aceita a mudanca se o pino ficou igual durante 50 ms
  if (millis() - instanteMudanca > DEBOUNCE_MS && leitura != estadoEstavel) {
    estadoEstavel = leitura;

    if (estadoEstavel == LOW) {         // conta so quando carrega, nao quando larga
      contagem++;
      Serial.print("IMPULSOS: ");
      Serial.print(contagem);
      Serial.print(" | CHUVA: ");
      Serial.print(contagem * MM_POR_BASCULA, 2);
      Serial.println(" mm");
    }
  }
}

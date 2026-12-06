/*
  Ficheiro:  teste_wifi.ino
  Proposito: testar a ligacao Wi-Fi e o envio de registos (Wokwi)
  Autores:   Rodrigo Borges, Jose Bras, Joao Segadaes (Grupo 2 - 121C)
  Data:      06/12/2026
  Versao:    1.1 - limite de ligacao aumentado para 30 s
*/

#include <WiFi.h>
#include <HTTPClient.h>

const char* REDE = "Wokwi-GUEST";      // rede simulada do Wokwi
const char* PASSWORD = "";
const char* SERVIDOR = "http://httpbin.org/post";   // servidor de testes
const unsigned long LIMITE_LIGACAO_MS = 30000;      // desiste ao fim de 30 s
const int REGISTOS_A_ENVIAR = 10;

void setup() {
  Serial.begin(115200);
  Serial.println("Teste do Wi-Fi");

  // 1) Ligar a rede, com limite de tempo
  unsigned long inicio = millis();
  WiFi.mode(WIFI_STA);
  WiFi.begin(REDE, PASSWORD, 6);
  while (WiFi.status() != WL_CONNECTED && millis() - inicio < LIMITE_LIGACAO_MS) {
    delay(100);
  }
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("ERRO: sem ligacao Wi-Fi ao fim de 30 s");
    return;
  }
  Serial.print("Ligado em ");
  Serial.print(millis() - inicio);
  Serial.println(" ms");
  Serial.print("Sinal (RSSI): ");
  Serial.print(WiFi.RSSI());
  Serial.println(" dBm");

  // 2) Enviar 10 registos e contar os que chegam
  int enviadosComSucesso = 0;
  for (int i = 1; i <= REGISTOS_A_ENVIAR; i++) {
    HTTPClient http;
    http.begin(SERVIDOR);
    http.addHeader("Content-Type", "text/csv");

    String registo = "2026-12-06T19:30:00Z,TEMP_AR," + String(15 + i * 0.1, 1) + ",C,OK";
    int codigo = http.POST(registo);
    http.end();

    Serial.print("Registo ");
    Serial.print(i);
    Serial.print(": resposta ");
    Serial.println(codigo);
    if (codigo == 200) enviadosComSucesso++;
  }

  Serial.print("Enviados: ");
  Serial.print(REGISTOS_A_ENVIAR);
  Serial.print(" | Confirmados pelo servidor: ");
  Serial.println(enviadosComSucesso);
  if (enviadosComSucesso == REGISTOS_A_ENVIAR) {
    Serial.println("RESULTADO: OK - todos os registos chegaram");
  } else {
    Serial.println("RESULTADO: FALHA - houve registos perdidos");
  }
}

void loop() {
  // nada: o teste corre so uma vez no arranque
}

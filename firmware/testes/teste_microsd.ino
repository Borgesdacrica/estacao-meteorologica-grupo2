/*
  Ficheiro:  teste_microsd.ino
  Proposito: testar a escrita e leitura no cartao microSD (Wokwi)
  Autores:   Rodrigo Borges, Jose Bras, Joao Segadaes (Grupo 2 - 121C)
  Data:      06/12/2026
  Versao:    1.0
*/

#include <SPI.h>
#include <SD.h>

const int PINO_CS = 5;
const int LINHAS_A_ESCREVER = 100;
const char* NOME_FICHEIRO = "/teste.csv";

void setup() {
  Serial.begin(115200);
  Serial.println("Teste do cartao microSD");

  if (!SD.begin(PINO_CS)) {
    Serial.println("ERRO: cartao nao encontrado");
    return;
  }

  // 1) Escrever 100 linhas no formato da estacao
  File ficheiro = SD.open(NOME_FICHEIRO, FILE_WRITE);
  if (!ficheiro) {
    Serial.println("ERRO: nao foi possivel criar o ficheiro");
    return;
  }
  for (int i = 1; i <= LINHAS_A_ESCREVER; i++) {
    ficheiro.print("2026-12-06T19:00:00Z,TEMP_AR,");
    ficheiro.print(i * 0.1, 1);
    ficheiro.println(",C,OK");
  }
  ficheiro.close();
  Serial.println("Escrita concluida");

  // 2) Ler o ficheiro de volta e contar as linhas
  ficheiro = SD.open(NOME_FICHEIRO);
  int linhasLidas = 0;
  String primeira = "";
  String ultima = "";
  while (ficheiro.available()) {
    String linha = ficheiro.readStringUntil('\n');
    linha.trim();
    if (linha.length() > 0) {
      linhasLidas++;
      if (linhasLidas == 1) primeira = linha;
      ultima = linha;
    }
  }
  ficheiro.close();

  Serial.print("Linhas escritas: ");
  Serial.println(LINHAS_A_ESCREVER);
  Serial.print("Linhas lidas:    ");
  Serial.println(linhasLidas);
  Serial.print("Primeira linha:  ");
  Serial.println(primeira);
  Serial.print("Ultima linha:    ");
  Serial.println(ultima);

  if (linhasLidas == LINHAS_A_ESCREVER) {
    Serial.println("RESULTADO: OK - nenhuma linha perdida");
  } else {
    Serial.println("RESULTADO: FALHA - faltam linhas");
  }
}

void loop() {
  // nada: o teste corre so uma vez no arranque
}

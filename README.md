# Estação Meteorológica da Quinta - Grupo 2 (121C)

Rodrigo Borges, José Brás e João Segadães - Colégio São Gonçalo

## Descrição

Estação meteorológica com ESP32 para a Quinta do Colégio de São Gonçalo. Mede de 10 em 10 minutos a temperatura, a humidade, a pressão, a chuva, o vento e a tensão da bateria, guarda tudo num cartão microSD (um ficheiro CSV por mês) e envia os dados por Wi-Fi. Avisa quando há risco de geada e quando a bateria está fraca. Entre medições a placa dorme para poupar energia.

Como ainda não há material, a implementação foi feita em simulação no **Wokwi**:
https://wokwi.com/projects/482688687310236673

## Componentes

| Função | Estação real | Simulação (Wokwi) |
|---|---|---|
| Placa | ESP32 DevKit | ESP32 DevKit C v4 |
| Temperatura e humidade | SHT31 | DHT22 |
| Pressão | BMP280 | BMP180 |
| Relógio | DS3231 | DS1307 |
| Registo | Cartão microSD | Cartão microSD |
| Chuva | Pluviómetro de báscula (0,28 mm por basculação) | Botão azul |
| Vento | Anemómetro de copos (1 impulso/s = 2,4 km/h) | Botão verde |
| Bateria | Divisor 100 kΩ / 220 kΩ | Potenciómetro |
| Alimentação dos sensores | MOSFET P | LED amarelo |
| Estado | LED | LED verde |
| Teste de rede | - | Interruptor (imita o router desligado) |

As trocas de componentes estão explicadas no Anexo P9 do protocolo da Fase 5.

## Esquema de ligações

| Ligação | Pino do ESP32 |
|---|---|
| I²C (relógio e pressão): SDA / SCL | 21 / 22 |
| Temperatura e humidade (DHT22) | 15 |
| Cartão microSD: CS / MOSI (DI) / MISO (DO) / SCK | 5 / 23 / 19 / 18 |
| Pluviómetro (pode acordar a placa) | 27 |
| Anemómetro | 26 |
| Medição da bateria | 35 |
| Alimentação dos sensores (MOSFET P, LOW = ligado) | 32 |
| LED de estado | 2 |
| Interruptor de teste da rede (só simulação) | 4 |

Os sensores e o cartão são alimentados a 3,3 V. O pluviómetro e o anemómetro ligam entre o pino e o GND (na estação real com pull-up de 10 kΩ).

## Como compilar

**No Wokwi:** abrir o link acima e carregar em ▶. As bibliotecas já estão no projeto (ficheiro `libraries.txt`).

**No Arduino IDE (estação real):**
1. Instalar o suporte para ESP32 (Gestor de Placas: "esp32" da Espressif).
2. Instalar as bibliotecas da tabela abaixo, com as versões indicadas.
3. Abrir `firmware/estacao/estacao.ino`.
4. Mudar `#define SIMULACAO 1` para `0` (ativa o sono profundo verdadeiro e o limite de 15 s na ligação Wi-Fi).
5. Mudar `INTERVALO_PADRAO_S` para `600` (10 min) e pôr o nome e a palavra-passe da rede em `REDE` e `PASSWORD`.
6. Escolher a placa "ESP32 Dev Module" e carregar.

## Bibliotecas

| Biblioteca | Versão | Autor | Licença |
|---|---|---|---|
| Arduino-ESP32 (WiFi, HTTPClient, SD, Preferences) | a do Wokwi | Espressif Systems | LGPL-2.1 |
| DHT sensor library for ESPx | 1.19.0 | beegee_tokyo | GPL-3.0 |
| RTClib | 2.1.4 | Adafruit | MIT |
| Adafruit BMP085 Library | 1.2.4 | Adafruit | BSD |

## Como funciona

O programa é uma máquina de estados (Fase 4):

ARRANQUE > MEDIR > REGISTAR > ENVIAR > REPOUSO > MEDIR ...

- Se um sensor ou o cartão falhar, passa pelo estado ERRO (LED pisca 3 vezes) e o ciclo continua com o que funciona.
- Sem rede, os registos ficam em `pendentes.csv` e são enviados quando a rede voltar.
- Com a bateria abaixo de 3,4 V mede 3 vezes menos e envia um aviso; abaixo de 3,2 V não liga o Wi-Fi.

Formato do CSV: `data_hora,grandeza,valor,unidade,estado`
Exemplo: `2026-12-06T20:47:38Z,TEMP_AR,15.3,C,OK`

## Configuração

O intervalo entre medições e o limiar de geada estão em `config/config.txt`. A estação lê este ficheiro sempre que envia dados, por isso basta alterá-lo aqui no GitHub (não é preciso reprogramar).

## Versões

| Etiqueta | O que foi acrescentado |
|---|---|
| v0.1 | Relógio + registo no cartão |
| v0.2 | Temperatura e humidade |
| v0.3 | Pressão |
| v0.4 | Pluviómetro e anemómetro |
| v0.5 | Envio por Wi-Fi e registos pendentes |
| v0.6 | Sono, bateria e LED de estado |
| v0.7 | Aviso de geada e configuração |
| v1.0 | Máquina de estados e tratamento de erros |

## Pastas

- `/firmware/estacao` - programa da estação
- `/firmware/testes` - teste de cada componente
- `/config` - configuração lida pela estação
- `/docs` - relatório e protocolos
- `/hardware` - esquemas e lista de materiais
- `/testes` - resultados
- `/media` - fotografias e vídeos

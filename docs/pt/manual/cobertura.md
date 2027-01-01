# FieldDeck Cobertura

[← Manual](README.md)

## O que é

Um mapeador de cobertura LoRa para as **duas redes, Meshtastic e MeshCore, na
mesma app**. Enquanto anda com o T-Deck, regista onde e com que sinal ouve a
rede, e mede também se a rede o ouve a si. Inclui um **analisador de espectro**
da faixa dos 868 MHz.

## Para que serve

Para saber até onde chega a rede e onde faltam repetidores: antes de instalar
um nó numa serra, para comparar antenas, ou para mostrar a cobertura de uma
zona. No fim exporta tudo para o Google Earth ou o QGIS. O espectro ajuda a
encontrar interferências e a escolher frequências.

A Cobertura não serve para conversar: para isso use a app Meshtastic ou a
MeshCore. Usa as definições dessas duas apps (frequência, canais, contactos),
mas só as lê e nunca as altera.

## Primeiros passos

1. Configure primeiro a app Meshtastic e/ou a MeshCore no mesmo T-Deck. A
   Cobertura usa as frequências e os contactos delas.
2. Ligue a antena e abra a Cobertura.
3. Escolha a rede com `R` (ou em *Configuração › Rede*):
   - **Meshtastic** ou **MeshCore**: ouve só essa rede;
   - **Alternar**: muda de rede a cada N segundos (60 por omissão), sem
     interromper uma medição.
4. Em *Configuração*, escolha um **alvo** para cada rede, que vai responder às
   sondas: um nó Meshtastic e/ou um repetidor MeshCore.
5. Espere pela posição do GPS (ícone verde) e comece a andar.

## Como funciona

**Amostras:** com GPS, cada pacote ouvido é uma amostra: posição, rede, quem
transmitiu (o último repetidor, não quem escreveu a mensagem), SNR e RSSI. Isto
mostra se **ouve** a rede naquele sítio.

**Sondas:** a cada N metros ou N segundos, o T-Deck envia uma sonda ao alvo:

- na Meshtastic, um traceroute (no máximo um a cada 30 s);
- na MeshCore, um trace ao repetidor, pelo caminho conhecido.

Se o alvo responder, fica a saber o sinal nos **dois sentidos**: ↓ como o T-Deck
o ouviu e ↑ como ele ouviu o T-Deck. Se não responder, o ponto fica marcado no
mapa com uma cruz vermelha. `P` envia uma sonda já.

**Sons:** um "tic" por cada sonda com resposta e dois sons graves por cada
sonda sem resposta. Assim pode andar sem olhar para o ecrã.

## Separadores

| | O que mostra |
|---|---|
| **Mapa** | as amostras coloridas pelo sinal (verde 5 dB ou mais, depois amarelo, laranja e vermelho abaixo de −10 dB). Círculo = Meshtastic, quadrado = MeshCore, anel = sonda. A rota da última sonda de cada rede aparece salto a salto, com o SNR: ida a verde vivo, volta a verde escuro, tracejado onde falta a posição. `F` filtra por rede |
| **Medição** | as duas redes lado a lado: último pacote ouvido, última sonda, respostas / sondas enviadas. Em baixo, o tempo no ar gasto na última hora |
| **Amostras** | a lista de amostras; OK mostra a escolhida no mapa |
| **Espectro** | o analisador de espectro (abaixo) |
| **Configuração** | rede, alternar, alvos, distância e tempo entre sondas, som, exportar KML, apagar, mapa online (Wi-Fi e estilo, comuns às apps) |

## Espectro

O rádio mede o nível de sinal numa frequência de cada vez e percorre a faixa.
O ecrã mostra:

- **gráfico:** o último varrimento (barras), os máximos (amarelo) e o ruído de
  fundo (cinzento). As linhas MT e MC marcam as frequências das duas redes, e
  as sub-bandas da UE com limite de 1 % e 10 % ficam sombreadas;
- **cascata:** uma linha por varrimento, a mais recente em cima, com a cor
  pelo sinal acima do ruído.

| Tecla | |
|---|---|
| OK | começa ou pára o varrimento |
| ↑ / ↓ | ↑ pormenor: 2 MHz centrados na frequência da rede (passos de 25 kHz); ↓ banda toda: 863–870 MHz (passos de 100 kHz) |
| ← → ou toque no gráfico | a varrer, move o cursor de frequência; parado, muda de separador |
| `M` / `C` | cursor na frequência Meshtastic / MeshCore |
| `F` | modo fixo: mede só a frequência do cursor e mostra os últimos 12 s |
| `S` | som no modo fixo: tiques mais rápidos quanto mais forte o sinal (para procurar uma fonte ou apontar uma antena) |
| `X` | limpa os máximos |

Enquanto o espectro varre, as redes ficam paradas e o T-Deck não transmite. Ao
sair do separador, volta à rede onde estava.

## Exportar os resultados

Na pasta `/fielddeck/mapper/` do cartão:

- `samples.csv`: uma linha por amostra. É lido de novo ao ligar, por isso pode
  continuar uma medição noutro dia;
- `cobertura.kml`: criado com *Configuração › Exportar KML*. Abre-se no Google
  Earth ou no QGIS.

## Problemas

| | O que fazer |
|---|---|
| não aparecem amostras | sem posição do GPS não há amostras: espere pelo ícone verde |
| as sondas nunca respondem | confirme o alvo; na MeshCore, o repetidor tem de estar nos contactos da app MeshCore |
| `sem definições (valores por defeito)` no arranque | abra primeiro a app Meshtastic ou a MeshCore e configure-a |

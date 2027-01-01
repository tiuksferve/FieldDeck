# FieldDeck Rádio

[← Manual](README.md)

## O que é

Uma caixa de ferramentas para radioamadores no T-Deck: posição e locator,
passagens de satélites com Doppler, Sol, Lua e propagação, registo de QSOs
(ADIF, QRZ e Cabrillo para concursos), repetidores de Portugal, DX cluster,
treino e emissão de CW e calculadoras de rádio.

## Para que serve

Para levar no bolso o que normalmente fica no computador da estação: numa
atividade portátil (POTA, SOTA), a seguir um satélite, num concurso ou numa
viagem. Não transmite em LoRa nem controla o rádio. Usa o GPS, o relógio, o
cartão, o altifalante e o **Wi-Fi**. O Wi-Fi só se liga quando é preciso
(atualizar dados, enviar ao QRZ, DX cluster) e desliga-se a seguir. Sem rede,
aparece uma mensagem e tudo o resto continua a funcionar com os últimos dados
guardados.

## Primeiros passos

1. Em **Configuração**, escreva o seu **indicativo**. Escreva também o
   **locator**, para usar quando não houver GPS.
2. Configure o **Wi-Fi** (nome da rede e palavra-passe) e o **fuso horário**.
   A rede Wi-Fi é comum às apps FieldDeck: se já a escreveu noutra app (no
   mapa online), já está aqui, e o que mudar aqui também muda nas outras.
3. Em **Configuração › Actualizar pela Internet**, descarregue os dados: satélites (CelesTrak),
   repetidores (REP) e propagação (hamqsl.com). Também pode carregar em `U`
   nos separadores.
4. Se usa o QRZ, escreva a **chave da API do logbook** (no site do QRZ:
   *Logbook › Settings*). Fica só no T-Deck.

A hora vem do GPS ou da internet (NTP). Sem hora certa não há passagens de
satélites nem registo.

Os algarismos `1` a `8` mudam de separador fora dos campos de texto.

## Separadores

### 1. Posição
O locator com 6 e 10 caracteres, as coordenadas e a hora UTC e local. `L`
pede um locator de destino e mostra a distância, o azimute e o percurso longo.

### 2. Satélites
As próximas passagens nas 24 horas, acima da elevação mínima. O QO-100 aparece
como "sempre"; o satélite que está a passar tem a marca "agora". Abra uma
passagem para ver:

- o gráfico polar do percurso e o azimute e a elevação de agora;
- as frequências já corrigidas do Doppler. ← → muda de transponder;
- nos transponders lineares, ↑ ↓ sintoniza em passos de 1 kHz (o uplink acompanha,
  invertido);
- `R` regista o QSO com o satélite já preenchido.

Pode receber um aviso alguns minutos antes de o satélite nascer (*Configuração
› Satélites › Aviso antes do AOS*). As frequências vêm de uma tabela incluída: confirme no site da
AMSAT antes de um passe. Também pode usar a sua própria tabela (ver *O que fica
guardado*).

### 3. Sol e Lua
Nascer e pôr do Sol, crepúsculo e a linha cinzenta (bom para DX em HF). Da
Lua: posição, nascer e pôr, fase, distância e a perda EME a 2 m. Mostra também
a propagação: índices solares (SFI, SSN, A, K, raios X) e o estado das bandas
de dia e de noite.

### 4. Registo
O livro de QSOs:

- **Registar:** escreva no campo escolhido; ↑ ↓ muda de campo e Enter regista.
  ← → percorre as frequências habituais ou os modos.
- **Avisos:** o T-Deck avisa se já trabalhou aquele indicativo e, em concurso,
  se o contacto é duplicado (mesma banda e modo). O número de série do concurso
  é automático.
- **Lista:** `Q` envia ao QRZ (até 50 QSOs de cada vez; os enviados ficam
  marcados), `C` exporta o Cabrillo do concurso e `D` duas vezes apaga um QSO.

**Concurso:** em *Configuração › Concurso*, inicie o concurso antes de começar
e termine-o no fim. Os QSOs feitos entretanto vão para o ficheiro Cabrillo.

### 5. Repetidores
Os repetidores da REP, do mais perto para o mais longe. `B` filtra por banda,
`M` por modo e `O` só os que estão no ar. O pormenor mostra as frequências de
saída e de entrada, o tom, os modos, a localização, se está no ar e uma
bússola a apontar para o repetidor. `R` regista um QSO
feito por ele.

### 6. DX cluster
`C` liga ou desliga o cluster. Entra com o seu indicativo e mostra os últimos
30 spots. `B` filtra pela banda, `X` limpa a lista e Enter passa o spot para o
registo.

### 7. Ferramentas
- **Calculadoras:** antenas (dipolo, vertical), ROE e potência (dBm, unidades S),
  perdas no cabo coaxial, percurso rádio (horizonte, zona de Fresnel, perda em
  espaço livre).
- **Consulta:** plano de bandas IARU Região 1, tons CTCSS, código Q e alfabeto
  fonético.
- **CW:** treino pelo método de Koch (com espaçamento Farnsworth), emissor de CW
  pelo altifalante e um temporizador que lembra de se identificar.

### 8. Configuração
Indicativo, locator, Wi-Fi, chave do QRZ, servidor do cluster, satélites
(elevação mínima e avisos), concurso, velocidade do CW, som, fuso horário e
ecrã.

## O que fica guardado

Na pasta `/fielddeck/radio/` do cartão:

| Ficheiro | |
|---|---|
| `registo.adi` | o registo, em ADIF. Cada QSO é gravado logo. Abre-se no Log4OM, no N1MM, no WSJT-X e noutros programas |
| `concurso.log` | o Cabrillo do concurso, para enviar à organização |
| `amateur.tle` | os dados orbitais dos satélites |
| `repetidores.csv` | a lista de repetidores |
| `solar.xml` | a última leitura da propagação |
| `satelites.csv` | opcional: a sua tabela de frequências. Copie `satelites-exemplo.csv` e altere-o |

O Wi-Fi e a chave do QRZ ficam só na memória do T-Deck, nunca no cartão. A
rede Wi-Fi fica num espaço comum a todas as apps FieldDeck.

## Problemas

| | O que fazer |
|---|---|
| "sem rede" ao atualizar | confirme o Wi-Fi em *Configuração*; os dados antigos continuam a ser usados |
| não aparecem passagens | falta a hora certa (GPS ou NTP) ou os dados dos satélites: atualize |
| o QRZ recusa o envio | confirme a chave da API do logbook; os QSOs que já lá estão são marcados como duplicados |
| o cluster não liga | precisa do indicativo e de Wi-Fi |

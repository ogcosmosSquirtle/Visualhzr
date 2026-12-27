# Plano de testes — Visualhzr

Objetivo: encontrar falhas antes de distribuir. Faz por esta ordem; cada bloco leva 5–15 min.
Quando algo falhar, abre um *Issue* no GitHub (modelo **Bug**) — ver o fim deste ficheiro.

## 0. Preparação
- [ ] Instala a build mais recente com o **instalador** (GitHub → *Actions* → último run verde → *Artifacts* → `Visualhzr-Installer-Windows`/`-macOS`). Testa as opções: só VST3, só Standalone, ambos, pasta VST3 extra. Confirma a desinstalação (*Definições → Aplicações*) e a reinstalação por cima de uma versão aberta no DAW.
- [ ] **FL Studio**: *Options → Manage plugins → Find installed plugins*; o Visualhzr aparece em *Installed → Effects → VST3*; **estrela** para favorito → aparece no menu do mixer.
- [ ] No DAW faz *rescan* de plugins. Confirma em **Definições (G) → About** a versão/build (ex.: `0.1.0 (main-a1b2c3d)`).
- [ ] Liga o **overlay de performance** com a tecla **D** (ou em Definições). Mostra DAW, formato, sample rate, buffer, fps, custo da UI e carga DSP. A linha *painting* diz quanto demora a pintar todas as janelas e quanto disso cai num só refrescamento do ecrã: se os fps descerem, manda uma imagem deste quadro.
- [ ] Descarrega o artifact **Visualhzr-test-signals** (ficheiros WAV de referência + `EXPECTED.md`).

## 1. Smoke test (em cada DAW que uses)
- [ ] Inserir o Visualhzr no **master**, carregar play: medidores e ecrãs reagem.
- [ ] Abrir e fechar a janela **10×** seguidas, com o áudio a tocar.
- [ ] Redimensionar a janela (canto inferior direito) para o mínimo e para ecrã inteiro.
- [ ] **Freeze** (F) com música a tocar, na página All: todos os ecrãs com a palavra FROZEN ficam parados; os cartões em baixo continuam.
- [ ] Percorrer as 6 páginas (teclas 1–6), freeze (F), tema (T), definições (G), guia (H).
- [ ] **Primeira vez** (a seguir a instalar): aparece o cartão por cima do botão da fonte. Sem som diz *PLAY SOMETHING*; com música passa a *SOUND IS COMING IN* e desaparece sozinho.
- [ ] **Linha de baixo**: nos primeiros 20 s de som diz *MEASURING* e quanto falta; só depois diz se está dentro do alvo. Em silêncio, loudness, dinâmica e correlação mostram traços (True peak e níveis: `-inf`), não zeros.
- [ ] **Avisos verdadeiros**: parte alta seguida de parte calma → o aviso "acima do alvo" sai logo. Música encostada a um lado e depois ao centro (ou parada) → o aviso de balanço sai. Um pico acima do teto → a linha de baixo continua a dizê-lo (*PEAKED AT…*) até carregares em **R**.
- [ ] **Painéis**: arrastar pela borda de cima, redimensionar pelas bordas/canto, duplo clique para maximizar, **+** para adicionar, **x** para remover. Mudar de página e voltar: a disposição mantém-se. Fechar e reabrir o projeto: idem.
- [ ] **Grupos**: aproximar duas janelas destacadas → laterais deformam-se como líquido, fusão ao tocar (alinhadas pelo topo); arrastar uma move o grupo; **botão descolar** (ao lado do x) afasta-a do grupo; Shift+arrastar move só uma; Alt+arrastar move sem íman. Fechar e reabrir o projeto: o grupo mantém-se.
- [ ] **Alinhar com a mini bar por perto**: fila de janelas no topo com a mini bar logo por baixo; largar mais uma janela na ponta da fila, uns pixels ao lado → fica à altura da fila e encostada a ela, sem degrau e sem buraco. Largar a mini bar na fila, por cima ou por baixo → nunca muda de tamanho.
- [ ] **Gotas em repouso**: deixar duas janelas perto uma da outra sem as juntar → as gotas recolhem-se em menos de 2 s e nada fica por cima dos medidores.
- [ ] **REC**: o botão só aparece com o rato no canto superior direito do monitor; a gravar, fica só um ponto discreto.
- [ ] **VU**: tocar um seno de 1 kHz a −18 dBFS RMS → ponteiro em 0 VU (referência −18). Mudar a referência no botão direito. Ponteiro sobe em ~0,3 s sem saltos.
- [ ] **Janela na ponta de uma fila encostada à borda do ecrã**: largar mais uma janela na ponta (e no meio) → a fila afasta-se e ela fica nivelada, dentro do ecrã, no grupo.
- [ ] **Stereometer**: ficheiro `04_left-only` → energia toda no raio **L**; `03_anti-phase` → nas zonas vermelhas (fora de fase); música normal → leque à volta de **M**.
- [ ] **Temas com cena** (T → Hyperdrive, Comic Villain, Boi Burro): página Free (monitor Art) → a cena reage (batidas, agudos, clip); parar o play no Boi Burro → cai a noite e os animais adormecem. Ver a carga da UI no overlay (D) com e sem cena.
- [ ] **Destacar**: botão com a seta num painel → abre janela própria (sem moldura). Movê-la para outro monitor, redimensionar, fechar (volta à página). Fechar a janela do plugin com janelas destacadas abertas: continuam a funcionar.
- [ ] Clicar em cada bloco de medição (abre o ecrã certo) e duplo clique (reset).
- [ ] Botão direito em cada ecrã: experimentar as opções.
- [ ] **Gravar o projeto, fechar e reabrir** → mesmo ecrã, mesmo alvo, mesmo tamanho de janela; a mini bar volta a abrir se estava aberta.
- [ ] Remover o plugin da pista com a janela aberta. Fechar o projeto com a mini bar aberta. **Sem crash.**

## 2. Precisão (com os sinais de teste)
- [ ] Os 8 ficheiros dão os valores do `EXPECTED.md` (±0.2 LU, ±0.3 dB).
- [ ] Compara numa música real com outro medidor em que confies (medidor do DAW, Youlean Loudness Meter, etc.): Integrated e True peak devem coincidir dentro de ±0.3.
- [ ] Mudar o alvo na linha de baixo (Streaming / Apple / Club...) muda as cores e os alertas de acordo.

## 3. Fonte de áudio (chip na linha de baixo)
- [ ] **No DAW**: "DAW track" reage só à pista/bus onde o plugin está.
- [ ] **No DAW → System audio**: tocar um vídeo no browser → o Visualhzr reage a esse som (sem precisar de tocar no DAW).
- [ ] **Standalone**: arranca em "System audio"; **nunca** se ouve o microfone nas colunas. Mudar para "Audio input" → reage ao microfone mas continua sem o reproduzir.
- [ ] **Escolher a entrada**: menu da fonte → *Choose the input* → outro microfone ou interface: os medidores seguem logo. *Channels and sample rate...* mostra só entradas. Fechar e abrir a app: lembra-se da entrada.
- [ ] **Entrada desligada a meio**: com um microfone USB ou uma interface escolhida, desligá-la: a linha de baixo diz "... is not connected: listening to ... instead". Voltar a ligá-la: a app volta a ela sozinha em poucos segundos. Abrir a app sem ela ligada: diz o mesmo e não esquece a escolha.
- [ ] **Ficheiros de tema** (T): "Customise", mudar uma cor e Save → aparece na lista, em "Yours", e o painel diz que guardou. No menu (três riscos, em baixo): exportar para o ambiente de trabalho; mudar outra cor, Save e importar o ficheiro exportado → entra como "Nome 2" e o teu fica igual. Importar um ficheiro qualquer (`.json` que não seja um tema) → diz que não é um tema. Save com o nome de outro tema teu → pede um segundo clique. Apagar está no menu e diz o nome do tema; o apagado está no lixo do computador.
- [ ] **Editor de temas** (T → Customise): passar o rato pelo retrato do aparelho → a peça destaca-se e diz o nome; clicar nela e arrastar uma cor → muda em toda a app, sem prender. "Whole theme" → uma cor muda o tema todo; "Surprise me" → um tema ao acaso. Setas no topo (ou Ctrl+Z) → volta atrás passo a passo. Sem guardar, voltar à lista e escolher outro tema → o que mudaste está em "Not saved yet". Corpo, ecrã e Art: cada opção mostra o que faz. Repetir numa janela pequena.
- [ ] **Números sempre inteiros**: encolher a janela até ao mínimo, com o painel de temas aberto e fechado, e uma janela destacada até ao mínimo. Um valor aparece inteiro ou não aparece; nunca cortado ("+0." em vez de "+0.97").
- [ ] **Microfone e fluidez**: com "Audio input" escolhido, abrir o seletor de temas (T) e mudar de página: continua fluido. O mesmo sem falar (microfone calado): os *fps* (tecla **D**) não descem.
- [ ] Mudar o dispositivo de saída do Windows enquanto captura: segue o novo dispositivo em ~1 s.

- [ ] **Gravar**: botão REC num monitor (ou numa janela destacada num canto do ecrã) a ouvir um podcast em "System audio" → parar → arrastar o clip para uma pista do DAW. O ficheiro fica em `Música/Visualhzr Recordings`.

## 4. "Sempre ligado" e reação em tempo real
- [ ] Fecha a janela, toca 30 s, reabre: Integrated já tem os 30 s medidos.
- [ ] Bypass do plugin no DAW: continua a medir (é só um observador; o áudio não muda).
- [ ] Silêncio > 0,5 s → "standby"; o primeiro som acorda os medidores **instantaneamente**.
- [ ] Parar o transporte: estado "idle" (se o DAW deixar de enviar áudio). Play → reset automático do Integrated (se *auto-reset* ligado).
- [ ] **Mini bar (M)**: abre, arrasta, encaixa no topo/base do ecrã, fica por cima de tudo; fecha a janela do plugin e a mini bar continua a funcionar. Muda o tema: a mini bar acompanha. Fechar e reabrir: no mesmo sítio, à frente das janelas destacadas.

## 5. Situações de uso real (onde aparecem os bugs)
- [ ] **Sessão pesada**: projeto com muitas pistas/plugins; ver a carga DSP no overlay (deve ficar ≈ 0,1–0,5 %) e que o DAW não dá cliques/xruns.
- [ ] **Várias instâncias**: Visualhzr em 10 pistas ao mesmo tempo, janelas abertas. Mudar o tema numa → todas mudam.
- [ ] **Buffer size**: 32, 64, 128 ... 2048 amostras (overlay mostra o valor). Sem cliques, medidores coerentes.
- [ ] **Sample rate**: 44.1 / 48 / 88.2 / 96 / 192 kHz; o seno de 1 kHz continua a dar -23.0.
- [ ] **Export/bounce offline** (mais rápido que tempo real): overlay mostra `OFFLINE`; o Integrated no fim = loudness do ficheiro exportado.
- [ ] **Pista mono**: o plugin carrega e mede (só 1 canal).
- [ ] **Monitores**: mover a janela/mini bar entre dois ecrãs; ecrãs com escala 125/150/200 % (Windows) e Retina (Mac): texto nítido, nada cortado.
- [ ] **Teclado**: atalhos com a janela focada; ver se o DAW "rouba" alguma tecla (anotar quais).
- [ ] **Longa duração**: deixar a tocar 1–2 h (ou em loop). Memória do DAW estável, sem abrandamentos.
- [ ] **Suspensão do computador** com o projeto aberto; ao voltar, tudo funciona.
- [ ] **Modo transparente**: com janelas destacadas no topo do ecrã, abrir o browser e carregar `Ctrl+Alt+V` → as janelas ficam quase transparentes e consegue-se clicar nos separadores / minimizar / ambiente de trabalho por trás delas. `Ctrl+Alt+V` outra vez → voltam ao normal. Mudar o atalho em Definições (G) → *Floating windows* e confirmar que o novo funciona. Arrastar *Transparency*: as janelas mostram logo a transparência, e o valor fica guardado.
- [ ] **REC num grupo**: juntar 2–3 janelas destacadas → só a da direita mostra o REC (rato no canto); separar → cada uma volta a ter o seu.
- [ ] **Boi Burro fora da moldura**: tema Boi Burro, destacar o monitor Art e juntar-lhe outras janelas lado a lado. Com música, ao fim de uns segundos o boi ou o burro vai a uma janela vizinha e volta; os pássaros voam para as outras janelas. Mover o grupo enquanto andam: acompanham. Separar o grupo ou mudar de tema: voltam logo para casa.
- [ ] **Night Drive / Fractal**: monitor Art com música e em silêncio (o trânsito desaparece em silêncio); ver a carga de CPU no overlay (D). No Fractal o zoom vai sempre para dentro, sem voltar atrás nem ziguezaguear; ao fim de cerca de um minuto chega a uma cópia do conjunto inteiro e continua por outro caminho, sem corte. No Night Drive em faixa no topo do ecrã: os carros ultrapassados têm lado e saem pela borda do vidro; nunca atravessamos nenhum, nem ao mudar de faixa.
- [ ] **Seletor de temas**: abrir, percorrer a lista e escolher vários temas seguidos, com som a tocar: sem paragens. (As imagens dos temas preparam-se sozinhas logo depois de a app abrir.)
- [ ] **Art em 3D (placa gráfica)**: Night Drive, Fighter Jet, Hyperdrive e OG Towers abrem com ela ligada; ao fim de um instante a versão básica passa suavemente à 3D. Rust, Carbon, Lab Cream e Dusk abrem na básica; ligam-se com o botão direito no Art (*Draw this scene in 3D*) ou em Definições **G** → *3D* → *Themes*, e a escolha fica guardada. Com a tecla **D** aparece no Art o nome da placa, o tempo por imagem (ms) e o detalhe (%): apontar os três em janela pequena, em faixa no topo e em grande (em nenhum dos oito a cena pode ficar escura ou vazia: na b77 o Dusk ficava). **Aumentar a janela até ao ecrã inteiro**: a fluidez mantém-se e o detalhe fica alto (apontar a percentagem; na b63 o Night Drive ficava em 34 %). **Redimensionar sem parar durante um minuto**, do mínimo ao ecrã inteiro: o programa nunca se fecha; se fechar, abrir de novo e enviar o *COPY DIAGNOSTICS*. Se a placa não aguentar, a cena volta à básica e o menu diz porquê. **Escolher a placa** (só com mais do que uma): Definições → *3D* → *Card*, ou botão direito no Art → *Graphics card*.
- [ ] **Quebras de velocidade** (D, janelas pequenas no topo): Dolphin com a música em pausa, Boi Burro num grupo de janelas (o boi ou o burro sai de vez em quando para a janela ao lado), OG Towers e Dusk: apontar o valor mais baixo de cada um.
- [ ] **Fighter Jet**: o painel de instrumentos em janela pequena, faixa, quadrado e coluna: os mostradores mexem com o som, nada cortado; no clip acende CLIP.
- [ ] **Carbon em 3D, janela alta**: de nariz para cima; levanta do chão com o volume; no clip deita fogo pela ventoinha.
- [ ] **Signal**: ao fim de 15 a 30 s de música uma obra derrete-se na seguinte (uns 3 s, sem corte nem borda a atravessar a imagem); ver as cinco.
- [ ] **Comic Villain em faixa larga**: altifalante à esquerda, vilão com a cidade ao centro, olhos à direita; nada por cima da legenda.
- [ ] **Barra da janela (app sozinha)**: não há barra de título por cima da app; arrasta-se pelas partes vazias da barra de cima, minimiza e fecha à direita, e a placa VISUALHZR abre o menu (dispositivos de áudio, guardar/abrir configuração, começar de novo). No Windows, arrastar até um lado do ecrã encaixa a janela.
- [ ] **Uso do processador**: com a janela tapada por outra ou minimizada, o uso no Gestor de Tarefas cai (10 imagens por segundo em vez de 60 ou 72) e volta ao normal assim que se vê; o espectrograma não fica com falhas nem comprimido.
- [ ] **Ponteiro do rato (Windows)**: com janelas destacadas abertas, escrever noutro programa com o rato parado sobre o texto: o ponteiro esconde-se e fica escondido, sem piscar a cada tecla. Se piscar: *Definições → COPY DIAGNOSTICS*, a linha *Pinned windows* diz que janela o causou.
- [ ] **Tamanho da janela**: fechar e abrir a app várias vezes não muda o tamanho da janela; redimensionar, fechar e abrir mantém o que ficou.
- [ ] **Instalador por cima**: instala por cima da versão anterior sem a desinstalar; os temas e as definições ficam; se houver uma cópia extra do VST3, também é substituída. Com a DAW aberta, diz qual é o programa e pergunta se o fecha.
- [ ] **Atalho do modo transparente**: funciona com qualquer programa à frente; enquanto houver janelas destacadas (ou a barra mini) é só do Visualhzr, sem nenhuma fica livre para os outros programas; se outro programa já usar as mesmas teclas, a definição diz *(IN USE)*.
- [ ] **Rust (Marte)**: as cabeças dos gigantes seguem o espectro, viradas para a mais alta, e o helicóptero está sobre ela com a frequência certa (toca um tom puro de 1 kHz: deve dizer perto de 1 kHz); as rodas do rover sobem as pedras do caminho e as molas encolhem e esticam com a batida, sem as pernas mudarem de comprimento; no clip passa uma tempestade; ao parar a música anoitece e o rover adormece. Experimenta na faixa do topo, num quadrado, na vertical e na página Free.
- [ ] **Rust em 3D (o portal)**: botão direito no Art → *Draw this scene in 3D*. Com o monitor X-Y ao lado: música mono dá uma fenda de pé, uma mistura larga abre-o, e a forma e a inclinação são as da figura; o número junto do helicóptero é a largura que o X-Y diz. Mais alto, maior; ao parar a música fecha-se por completo e os dois colossos largam-no e adormecem. As lâmpadas no ombro de cada um (L e R) sobem com o VU do seu canal, também na faixa do topo. Há um só portal, em qualquer janela.
- [ ] **Rust em 3D, detalhe**: com a tecla **D**, apontar os ms e o detalhe (%) em janela pequena, na faixa do topo e em ecrã inteiro. Na b82 o detalhe descia muito ao aumentar a janela. Na placa simulada do Windows cada imagem passou de 467 para 140 a 180 ms (três medições); falta medir numa placa a sério.
- [ ] **O Art não recomeça**: com o Hyperdrive, o Night Drive ou o Rust, mudar o tamanho da janela do Art, destacá-la, fechá-la (volta à página) e ir a outra página e voltar: a cena continua onde estava, sem voltar ao princípio e sem passar pela versão básica.
- [ ] **Oscilloscope**: o painel lê-se em todos os formatos, nada tapa nada; os botões mexem com a música, TRIG'D acende na batida.
- [ ] **Mudar de tema**: na página Free, passar do Rust para vários outros, uns atrás dos outros: nunca fica nada do tema anterior no fundo.
- [ ] **Night Drive, qualquer tamanho**: alargar e estreitar a janela devagar: grelhas, rádio, mostradores e botões nunca se tocam; o rádio aparece inteiro ou não aparece.
- [ ] **Fighter Jet em coluna**: o aro da canópia é redondo em cima, com pernas quase direitas; as caixas SPD/ALT ficam dentro dele.
- [ ] **Fluidez, tema a tema**: tecla **D**, som a tocar, com as janelas pequenas no topo do ecrã como no dia a dia. Os *fps* devem andar perto de 60 em todos os temas, também em Hyperdrive, OG Towers, Night Drive e Fractal. Se algum descer: **Definições → About → COPY DIAGNOSTICS** com esse tema aberto (o relatório diz quantas imagens por segundo faz cada cena e quanto custa cada uma) e dizer que tema e que janelas estavam abertas.
- [ ] **Menus à frente** (Windows): botão direito em qualquer janela destacada, com o alfinete ligado → o menu aparece por cima dela e das outras.
- [ ] **Leitura**: os números dos cartões estão sempre acesos, com a unidade ao lado; só um cartão de cada vez pisca, o mesmo de que fala a frase em baixo. Numa janela estreita, os botões da direita passam a um menu com nomes. Em janelas pequenas, o que saiu do X-Y e do Stereometer aparece com o rato em cima.

### Particularidades por DAW
| DAW | O que testar especificamente |
|---|---|
| Ableton Live | Desligar/ligar o *device*; *Freeze/Flatten* da pista; arrastar o plugin entre pistas. |
| FL Studio | Mixer insert e master; "Make unique"; janela *detached*; *Smart disable* ligado. |
| Logic Pro (AU) | Pistas sem seleção (Logic suspende processamento); *Bounce in place*; *auval* sem erros. |
| Cubase / Nuendo | Opção "Suspend VST3 processing when no audio signals are received". |
| Reaper | *Anticipative FX processing*; render com `Dry run`; várias janelas flutuantes. |
| Studio One | *Low latency monitoring*; *Transform to audio*. |
| Bitwig | Modos *plug-in hosting* (Within Bitwig / Together / By manufacturer / Individually). |
| Pro Tools | Ainda não suportado (precisa de AAX). |

## 6. Como reportar um bug
1. Abre o Visualhzr → **G** (Definições) → **About → COPY DIAGNOSTICS** (copia versão, DAW, formato, sistema, sample rate, buffer, carga e definições).
2. GitHub → **Issues → New issue → Bug**. Cola o diagnóstico, descreve os passos para repetir, o que esperavas e o que aconteceu. Um screenshot ou vídeo curto ajuda muito.
3. Se o DAW **crashou**: anexa o relatório de crash
   - macOS: `~/Library/Logs/DiagnosticReports/` (ficheiro com o nome do DAW, `.ips`)
   - Windows: o DAW costuma gravar um `.dmp`/log na sua pasta de dados; também *Visualizador de Eventos → Registos do Windows → Aplicação*.

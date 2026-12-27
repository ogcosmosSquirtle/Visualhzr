<img src="resources/icon/icon_256.png" width="112" alt="HZR">

# VISUALHZR — visualizador de áudio e medidor de loudness em tempo real

Plugin **VST3 / AU / LV2 / Standalone** (AAX preparado) para Windows, macOS e Linux.
Um visualizador sempre pronto, a correr ao lado do trabalho, com uma interface de instrumento de
laboratório (chassis + ecrã com feixe de fósforo) e identidade visual própria.

![Visualhzr](docs/screenshots/main-cream.png)

---

## O que faz

| | |
|---|---|
| **Espaço de trabalho livre** | Cada ecrã, o painel de níveis e cada bloco de medição é um painel: arrasta-o (borda de cima, aparece ao passar o rato) para qualquer sítio, redimensiona por qualquer borda/canto, com encaixe magnético. Duplo clique na borda de cima maximiza. **+** adiciona quantos ecrãs quiseres (até repetidos) |
| **Páginas** | As abas do topo são páginas com disposições prontas: Overview, Master, Stereo (X‑Y + stereometer + VU), Spectral, **All (8 ecrãs ao mesmo tempo)** e Free (com o monitor Art). Cada página guarda a tua disposição. **Adicionar um painel arruma a página**: o painel novo vai para o maior espaço livre ou, se não houver, o maior painel divide-se e dá-lhe metade (animado) — nunca fica por cima de outro |
| **Janelas flutuantes** | Qualquer painel pode ser destacado para uma janela **sem moldura**, em qualquer sítio do ecrã (até noutro monitor), por cima das outras aplicações enquanto o **alfinete** estiver ligado (ligado por defeito; desligado, o browser e as outras apps podem vir para a frente; para chegar ao que está por trás sem as tirar do topo há o modo transparente). Move-se pela barra que aparece ao passar o rato; redimensiona pelas bordas. Fecha (x) e o painel volta à página. Um grupo de janelas fica "sempre por cima" (alfinete) como um todo. **Modo transparente**: `Ctrl+Alt+V` (funciona mesmo com outra app em foco; muda-se em Definições **G** → *Floating windows*) deixa as janelas destacadas e a mini bar quase transparentes e os **cliques passam para o que está por trás** (separadores do browser, minimizar, ambiente de trabalho); o mesmo atalho volta ao normal. Quão transparentes ficam escolhe-se em *Transparency* (10 a 95 %), e vê-se nas janelas enquanto se arrasta |
| **Grupos magnéticos** | Ao aproximar janelas destacadas (e a mini bar) as **laterais incham como gotas** e tocam-se a meio (deixadas perto sem se juntarem, as gotas recolhem-se ao fim de um instante); ao juntarem-se as caixas ficam **encostadas corpo a corpo** (sem ponte entre elas), com uma breve ondulação de fusão, num grupo que se move junto, alinhado pelo topo. Uma janela que se junta a um grupo fica **nivelada com a vizinha e do mesmo tamanho**: ao lado, a mesma altura da fila; por cima ou por baixo, a mesma largura da coluna (o mesmo ao inseri-la entre duas). Quem decide é **uma só vizinha**, aquela com quem partilha mais lado, e as janelas alinham primeiro umas com as outras e só depois com a mini bar; a **mini bar mantém sempre o seu tamanho**. Sem espaço para ela (a fila já encosta à borda do ecrã) o grupo **afasta-se para lhe dar lugar** e, se a soma for maior do que o ecrã, todas encolhem o necessário. Um grupo inteiro largado junto a outro só se alinha. Encostar um grupo ao topo deixa-o mesmo no topo. As caixas e os grupos **nunca saem das bordas do ecrã**. **Redimensionar em grupo**: numa fila, a altura muda em todas; numa coluna, a largura; as vizinhas deslizam para continuarem encostadas. **Shift / Ctrl + redimensionar** muda só essa caixa. Ao fechar uma caixa destacada ela volta à **página e ao sítio de onde saiu**. Botão **descolar** (ao lado do x) separa a janela do grupo. **Shift + arrastar** move só uma janela, **Alt + arrastar** move sem íman. O íman puxa aos poucos (a janela desliza para o vizinho em vez de saltar) e os deslizes (abrir espaço, separar, arrumar) acompanham a frequência do ecrã e abrandam ao chegar |
| **Arrumar com um clique** | Botão de janelas na barra de topo (**W**) ou no cabeçalho de qualquer janela destacada: todas as janelas destacadas ficam **alinhadas num só grupo** ao longo do **topo** ou do **fundo** do ecrã (uma fila com a mesma altura) ou da **lateral esquerda / direita** (uma coluna com a mesma largura), pela ordem em que estão, cada uma com as suas proporções; a mini bar sai da frente. **Conjuntos de janelas**: guarda as janelas destacadas (quais monitores, onde, em que grupos) com um nome e volta a abri-las num clique — ficam nas preferências da suite, para todos os projetos e o standalone; ao abrir um conjunto, as janelas que estavam abertas ficam guardadas como "(previous windows)" |
| **Gravar clips** | Botão **REC** discreto (cinzento claro, só aparece com o rato no canto do monitor) em cada monitor e na barra de topo: grava o que o Visualhzr está a ouvir (DAW, sons do sistema ou entrada) para WAV 24-bit em `Música/Visualhzr Recordings`. No fim aparece um **clip que se arrasta diretamente para uma pista do DAW**. Num grupo de janelas destacadas há **um só REC para o grupo** (na janela mais à direita) |
| **Fonte de áudio** | DAW (a pista onde está), **Sons do sistema** (tudo o que o computador reproduz, sem microfone) ou Entrada de áudio (Standalone). O Standalone **nunca** reproduz o som de entrada nas colunas. **Windows**: captura WASAPI da saída por defeito. **macOS 14.2 ou mais recente**: um *process tap* do Core Audio (sem drivers); na primeira vez o macOS pede autorização para **gravação de áudio do sistema** (se recusada, fica em silêncio: Definições do Sistema › Privacidade e Segurança › Gravação de ecrã e áudio do sistema › só áudio do sistema). **Entrada de áudio**: escolhe-se o microfone ou a interface no próprio menu da fonte (*Choose the input*; canais e taxa de amostragem em *Channels and sample rate...*, uma janela só com entradas); só o aparelho escolhido fica aberto (nenhuma saída), só enquanto essa fonte estiver escolhida; se for desligado, a app passa para a entrada por defeito do computador, **diz isso na linha de baixo** e volta sozinha ao escolhido quando ele for ligado; no macOS a app pede a autorização do microfone, e a linha de baixo diz porque não há som se for recusada ou se o aparelho deixar de responder. Em macOS mais antigo ou em Linux: um dispositivo *loopback* (BlackHole, PipeWire monitor) como entrada |
| **9 ecrãs** | Osciloscópio com trigger (a forma de onda fica parada) · X‑Y/goniómetro com rasto de fósforo · Espectro (hover mostra o tom mais próximo na frequência e no nível reais — interpolado entre bins e corrigido para a janela, em dBFS sem a inclinação de visualização, que está indicada no canto) · Espectrograma · Histórico de loudness vs alvo · Histórico de waveform com zonas de clip · **VU clássico** (ponteiros analógicos, balística de 300 ms, calibração AES17: um seno de −18 dBFS lê 0 VU com a referência −18; o mostrador segue o tema — madeira, papel de BD, metal… — ou marfim retroiluminado clássico) · **Stereometer** (nível polar: onde está a energia entre L, M, R e as zonas fora de fase; correlação, balanço, largura; numa janela larga e baixa as barras passam para o lado e o gráfico usa a altura toda) · **Art** (a cena viva do tema) |
| **6 blocos de medição** | Momentary · Short‑term · Integrated (EBU R128 com gating) · True peak (8 pontos por amostra + refinamento) · Dynamics (PLR, em LU, + LRA) · Correlação/largura |
| **Níveis** | Barras L/R com peak + RMS + hold + LEDs de clip, e barra de loudness com o alvo marcado |
| **Mini bar** | Faixa compacta, sempre por cima, que fica aberta mesmo com a janela do plugin fechada. Arrasta‑se e encaixa nos bordos do ecrã; volta a abrir onde a deixaste, à frente das janelas destacadas |
| **Estética** | Estilo "sujo futurista": grão, riscos, cantos cortados, molduras HUD, riscas de perigo nos alertas — tudo regulável no editor de temas (desgaste, cantos, marcas nos cantos) |
| **BPM & Key** | Monitor (página Free ou janela destacada) que estima o **andamento** e a **tonalidade** do que está a tocar, com a confiança de cada um: BPM com uma décima (a alternativa metade/dobro quando é igualmente provável), luz a piscar nas batidas, tonalidade (maior/menor), Camelot, relativa (marcada "as likely" quando a relativa maior/menor — que tem as mesmas notas — é quase tão provável) e as 12 notas ouvidas com as da escala acesas; mostra a **afinação** quando não é A = 440 Hz (ex.: 432 Hz). **Só corre enquanto o painel está aberto e ligado** (botão ON/OFF ou menu); desligado não gasta nada. Duplo-clique: recomeçar (nova música); depois de 2 s de silêncio a música seguinte começa do zero (a última leitura fica visível entretanto). Ver "Exatidão". **Andamento exato**: o período é afinado com um "pente" de batidas ao longo de toda a janela e, quando o BPM inteiro explica o som tão bem como a estimativa fina, mostra o inteiro (um DAW a 140 dá 140,0, não 139,9); num DAW, quando o que se ouve concorda com o andamento do projeto, mostra o valor do próprio DAW ("= DAW tempo"); se não concorda, mostra o que ouve e o do projeto ao lado. **Tonalidade estável no ecrã**: uma tonalidade quase tão provável (a relativa, a quinta) só a substitui depois de liderar alguns segundos ou se liderar claramente |
| **Cenas vivas** | Temas com uma cena animada que reage à música, atrás dos painéis e no monitor **Art**: **Hyperdrive** (terreno 3D feito do espectro real a voar na tua direção, que continua numa planície até ao horizonte: graves junto à estrada, agudos nos lados, cristas a magenta, uma onda de luz a cada batida, a estrada vibra com a forma de onda), **Comic Villain** (BD clássica: cores planas, sombras pretas sólidas, contorno de luz e tracejado; explosões com estilhaços e fumo nas batidas, notas musicais a sair do microfone, uma cidade a tinta cujos prédios são as 24 bandas, com as janelas a acender até ao nível de cada uma, uma lua que salta na batida; vinhetas à volta: o altifalante a bombear nos graves ("WUB!"), os olhos dele em grande plano a seguir o balanço, e a cidade à volta numa verdadeira **tira de BD** quando a janela é larga; raios e olhos vermelhos no clip; vilão mascarado ao microfone, pontos de impressão, linhas de velocidade, onomatopeias nas batidas e "KRAK!" no clip; de vez em quando a cabeça do boi ou do burro espreita, o vilão dispara laser pelos olhos, ela fica queimada e foge), **Boi Burro** (planície alentejana em desenho animado: sobreiro, serras ao longe, uma aldeia caiada com a sua igreja, vinhas, moinho e celeiro; o boi acena com os graves, o burro mexe as orelhas com os agudos; ovelhas que levantam a cabeça nos graves, uma galinha com os pintos a debicar a compasso, um trator que fumega nas batidas e, numa janela larga, uma cegonha no ninho a bater o bico com os agudos; no clip o burro zurra "I‑Ó!" e o boi responde "TÁS TODO INCHADO!"; os pássaros levantam voo do sobreiro nas batidas fortes, caem bolotas com os graves, as velas do moinho rodam com o volume; em silêncio cai a noite e adormecem). **Fighter Jet** (voo de caça visto do cockpit sobre o mesmo terreno musical, em visão noturna: inclina com o balanço estéreo, levanta o nariz nas batidas, HUD com rumo, escada de inclinação, velocidade/altitude e "PULL UP" no clip; o **painel de instrumentos** mostra som a sério: espectro, VU L e R, radar com um eco por banda, o terreno visto de cima, horizonte artificial e lâmpadas de aviso — numa faixa larga também a forma de onda e a figura estéreo), **Dolphin** (ecrã de pontos de auto-rádio: barras de espectro e um mar calmo, cuja ondulação sobe com o volume; cada batida de graves cai na água como uma gota e as ondas espalham-se; o golfinho nada ao sabor da ondulação e salta de vez em quando, numa batida), **Night Drive** (na primeira pessoa a conduzir de noite na autoestrada: com a música aparece trânsito e o carro corta entre as faixas nas batidas, inclina-se nas mudanças de faixa, o volante vira, os dados pendurados no espelho abanam; os ponteiros do quadrante são um **VU meter estéreo** (L/R, balística VU, mesmo 0 VU do monitor VU) com velocidade e mudança em digital, luzes de mudança no clip, o rádio do carro mostra o espectro; camiões, pórticos com sinais, reflexos dos farolins na estrada molhada, olhos-de-gato), **Fractal** (um **zoom sem fim no conjunto de Mandelbrot**: cada mergulho segue um de oito caminhos exatos — cavalos‑marinhos, elefantes, espirais, ramos — até uma cópia minúscula do conjunto inteiro, onde o mergulho seguinte começa sem corte nenhum: nunca volta atrás nem procura caminho; a velocidade acompanha o volume, cada batida dá um empurrão suave, as cores rodam com a música; é calculado num thread próprio e a imagem é ampliada suavemente entre frames). **Boi Burro fora da moldura**: quando o monitor Art está num grupo de janelas destacadas, de vez em quando o boi ou o burro sai e vai visitar as janelas ao lado (atravessa as junções como se fosse um só ecrã), fica a olhar e volta; os pássaros do sobreiro voam pelas outras janelas, pousam e regressam. Os dois conversam ("OLHA AÍ OH BOI!", "OH BURRO!", "DÁ PA TODOS?", "OH BOI BURRO!", "OH BURRO BOI!"…) e no clip o boi responde "TÁS TODO INCHADO!" ou "OLHA AÍ O BARULHO OH ESTÚPIDO!". **Cada tema tem o seu próprio Art** (Grime: **drone térmico** — a cidade vista de cima por uma câmara de infravermelhos: torres com janelas acesas, fábricas a fumegar com os graves, pátios, depósitos, parques com gente, um rio com pontes; os telhados aquecem com o espectro, o trânsito brilha nas ruas, nas batidas fortes um telhado rebenta num clarão de calor e o drone fixa-o (a mira segue-o enquanto a cidade passa, com o feixe laser e a distância), e de vez em quando passa um helicóptero com o rotor incandescente; comboios num viaduto, navios no rio, um estádio cujas bancadas são o espectro, uma onda de calor que corre pelos telhados a cada batida, carros seguidos pelo sensor, uma escala de cores com a marca do volume e uma segunda imagem, ampliada e a preto e branco, do alvo; Rust: **Marte** ao fim do dia, onde tudo é ferrugem — um pequeno rover atravessa a planície e, no horizonte, 24 gigantes de metal enferrujado, a sair de escotilhas meio tapadas pela areia, são o espectro: cada um estica o pescoço até o topo da cabeça estar tão alto quanto a sua banda é forte (de -78 a -18 dBFS; cada peça do pescoço vale 15 dB, por isso os anéis às riscas são uma escala), com as frequências escritas ao pé; olham todos para a banda mais forte (piscam os olhos, cada um a seu tempo, e fazem sombra na areia), e um helicóptero paira sobre ela, ilumina-a com o seu feixe de luz e diz a sua frequência; os médios fazem o rover andar mais depressa; as rodas sobem as pedras do caminho e o corpo anda sobre molas, com pernas que dobram e nunca mudam de comprimento: cada bombo empurra-o para baixo e ele balança, quanto mais graves mais baixo anda, e levanta pó; os agudos são areia no vento, o volume é o brilho do sol, o balanço vira-lhe a cabeça e inclina-o para o lado de onde vem o som; no clip passa uma tempestade de areia e ele franze a pala; em silêncio anoitece, adormecem todos (dos gigantes só ficam as antenas de fora, com uma luzinha), e vêem-se as estrelas, uma lua e a Terra; ao canto, a hora verdadeira em Marte (a do meridiano zero, calculada do relógio do computador); Lab Cream: **espectro isométrico 3D**, com um cartão de dados (banda mais forte, graves/médios/agudos) e um eixo 3D alinhado com o gráfico (numa faixa comprida é visto de frente, com o cartão à esquerda e o eixo à direita; numa janela alta, as bandas empilham-se dos graves, em baixo, aos agudos, em cima, cada uma um bloco 3D que cresce para a direita, com os últimos instantes em degraus atrás); Carbon: **esfera espectral** — cada latitude é uma banda, graves a sul, agudos a norte; Signal: **op art** a preto e branco — uma galeria de cinco obras que se vão derretendo umas nas outras ao ritmo da música: riscas por onde rolam três bolas (graves, médios, agudos), uma parede de esferas que incham como as barras de um equalizador, um túnel axadrezado cuja parede é o espectro, dois jogos de círculos que se cruzam e um chão e um teto sem fim; só há cor onde o som a põe (o tema todo é preto, branco e um único vermelho, guardado para o que está alto ou errado), e no clip a imagem passa um instante a negativo (no máximo uma vez a cada 2,5 s: nunca pisca como um estroboscópio) (os monitores de estúdio continuam disponíveis no editor de temas); Phosphor: **terminal de ecrã verde** que imprime o que ouve — dumps hexadecimais das bandas, batidas com o andamento em BPM, espectro em ASCII; Amber: **radar âmbar** — o feixe roda e deixa o eco no fósforo até à volta seguinte: a costa por onde se navega, a ondulação com os graves e cada banda do espectro como um contacto no seu rumo (quanto mais alta, mais perto); ao lado, os últimos seis segundos do espectro e o traço de agora; Oscilloscope: osciloscópio com oito figuras 3D em fio (cubo, nó de trevo, Saturno, icosaedro, hélice, toro, lótus, microfone) que se transformam umas nas outras e deitam um eco a cada batida, sobre o relevo do espectro dos últimos segundos, com o painel da frente em metal escovado: secções gravadas, dois botões grandes que são instrumentos a sério (LEVEL VU mostra o nível, PEAK HZ a frequência mais forte, cada um na sua escala), pequenos (volume, agudos, balanço, batida), comutadores, lâmpadas (TRIG'D acende na batida, READY com som) e as duas entradas com os cabos ligados; Arctic: aurora sobre um lago gelado; Dusk: túnel neon; OG Towers: torres de luz 3D, também atrás dos painéis — numa janela larga a câmara anda no meio delas, baixa em silêncio e a subir com o som), escolhido no editor de temas (*Art*). Motor 3D por software em `suite_core` (serve todo o pack) |
| **Temas** | 18 presets: Grime (defeito), Rust, Lab Cream, Carbon, Phosphor, Amber, Arctic, Dusk, **Oscilloscope** (osciloscópio de laboratório clássico: alumínio escovado, painel azul, CRT verde com grelha), **Fighter Jet** (cockpit: HUD verde, âmbar/vermelho de alerta, escada de inclinação no fundo), **Dolphin** (auto-rádio dos anos 90: plástico preto brilhante, números LCD de 7 segmentos; em standby um golfinho feito de pontos salta da linha de água e, quando o som volta, desfaz-se e os pontos formam a onda sonora), **OG Towers** (arranque de consola Y2K: vidro fosco azul e torres de luz), Hyperdrive, Comic Villain, Boi Burro, **Night Drive** (interior de carro: plástico brilhante, mostradores laranja, números digitais), **Fractal**, Signal. Superfícies (metal escovado / plástico brilhante / vidro fosco / **tinta de BD** / **madeira**), cena viva, números LCD, grelha de osciloscópio, fundo e mascote reguláveis. **Editor de temas** (T): um clique põe um tema; “Customise” abre-o em quatro páginas curtas (cores, corpo, ecrã, Art). As cores escolhem-se num **retrato do aparelho**: clica-se na peça que se quer mudar, ou escolhe-se **uma só cor e o tema inteiro segue-a**. Tudo se anula e refaz (Ctrl+Z), e um tema mudado e não guardado fica na lista enquanto a janela do plugin estiver aberta (o texto é sempre ajustado para se ler: contraste mínimo de 4,5:1 sobre o fundo onde está, nos 18 temas e nos teus), brilho, espessura do feixe, rasto de fósforo, arredondamento, scanlines CRT. **Seletor em galeria**: cada tema é um pequeno aparelho com a sua cor e o seu Art; o tema em uso fica contornado, e os teus aparecem primeiro, num grupo à parte. Guardar / importar / exportar `.json`: um tema importado nunca substitui um teu (se já tens um com esse nome, entra como "Nome 2"), substituir pede um segundo clique e o que apagas (no menu do tema) vai para o lixo do computador. O tema é **partilhado por todas as instâncias e por todos os plugins do futuro pack**, ao vivo |
| **Alvos de loudness** | Streaming −14 · Apple −16 · Loud master −9 · Club −7 · EBU R128 −23 · ATSC −24 · Mixing −18 · Custom. Todas as cores (verde/âmbar/vermelho) adaptam‑se ao alvo |

### Abre depressa
- O ecrã de espera (logo **VISUALHZR** e *by hyzer*) aparece de imediato: na app Standalone ainda antes de abrir o dispositivo de áudio, e dentro do plugin enquanto os painéis se preparam.
- Os painéis são preparados por trás do logo e só aparecem prontos, sem engasgos.
- As texturas (madeira, metal, pontos de BD…) só são geradas quando o tema as usa.
- No Windows, o Standalone procura apenas dispositivos **WASAPI**. Saltar o DirectSound encurta a procura de dispositivos.
- Medir: `Visualhzr Preview --bench-startup --theme "<tema>"` (tempo até ao logo e até ao conteúdo).

### Sempre ligado, sempre pronto
* O motor de medição corre **no thread de áudio, o tempo todo** — também com a janela fechada e com o plugin em *bypass*. Quando abres a janela, os valores já estão atualizados.
* Custo: **≈0,55 % de um core** (medido: 60 s de áudio estéreo 48 kHz em ~325 ms; o true peak de alta precisão é a maior parte).
* **O Art não recomeça**: ao mudar o tamanho da janela, ao destacá-la, ao devolvê-la à página ou ao voltar de outra página, a cena continua onde estava.
* **Art em 3D pela placa gráfica**: ligada de origem no Night Drive, OG Towers, Hyperdrive e Fighter Jet; Rust (com ela, em vez dos 24 gigantes, um **portal** no céu com a forma da figura do monitor X-Y: uma fenda de pé quando o som é mono, mais larga quanto mais larga é a mistura, inclinada para o canal que está sozinho, deitada quando os canais se anulam; o tamanho é o volume, e em silêncio fecha-se por completo. Os comprimentos são aproximados entre si, como num ecrã em dB, para que uma mistura estreita também se veja; lá dentro corre a própria figura. Seguram-no dois colossos, um por canal, com *L* e *R* pintados no ombro e, por baixo, sete lâmpadas que são o VU desse canal, de -18 a 0 VU de 3 em 3; puxam com o peso do corpo, mais inclinados quanto mais largo está, e quando o som pára largam-no e adormecem. O helicóptero ilumina o portal e diz a largura estéreo, a mesma do monitor X-Y), Carbon (um motor a jato sem capota: ventoinha nos graves, turbina nos agudos, cada disco tão largo quanto a sua banda; a tubeira abre e a chama cresce com o volume, os agudos deitam fagulhas; numa janela alta fica de nariz para cima, assente na chama, e levanta do chão com a música; no clip "tosse" fogo pela ventoinha), Lab Cream e Dusk também a têm, para quem a quiser ligar (Definições → *3D*, ou botão direito no Art). Com ela o processador gasta muito menos por imagem: medido, 0,01 a 0,3 ms em vez de 0,2 a 2,5 ms, conforme o tema e o tamanho da janela. A app lê no relógio da própria placa quanto cada imagem custa e escolhe o detalhe para gastar 5 ms numa janela pequena e até 9 ms numa do tamanho do ecrã (até 160 % numa pequena e 140 % em ecrã inteiro, para arestas mais lisas); enquanto uma imagem viaja para a memória, a placa já desenha a seguinte. Se nem no detalhe mínimo chegar, a cena volta sozinha à versão básica. Dá sempre prioridade ao resto do computador. Se um driver fechar o programa ao arrancar a placa, a 3D fica desligada na abertura seguinte.
* Interface: fundos, molduras e texturas renderizados uma vez e reutilizados; FFT só quando há um espectro visível; ritmo de frames por tempo (um ecrã de 144 Hz não custa 144 desenhos/s).
* A análise visual (FFT, etc.) só corre quando há algo visível, e uma só vez por frame mesmo com a janela principal e a mini bar abertas.
* **Cada cena no seu thread**: o monitor Art e o fundo das páginas desenham-se fora da interface; os medidores nunca esperam por eles. O intervalo entre imagens é um número inteiro de varrimentos do ecrã, para o movimento sair regular (a 60 Hz, 60 por segundo; uma cena de fundo que não caiba entre duas imagens do ecrã passa a metade do ritmo). **Janelas enormes mantêm a fluidez**: acima de cerca de 1070×600 pontos a cena é desenhada nesse tamanho e ampliada uma só vez, e tudo (imagem, molduras, vidro) é feito nos píxeis reais do ecrã, também a 125 e 150 %. Num PC mais lento, a cena baixa sozinha a resolução interna (3/4, depois 1/2) e só depois o ritmo, e volta a subir quando há folga.
* **O que não se vê não gasta**: uma janela minimizada ou toda tapada por outras passa a 10 imagens por segundo (os históricos continuam certos, e quem a grava com o OBS continua a recebê-la) e volta ao ritmo do ecrã mal se veja um bocado dela.
* **Desempenho medido, cena a cena** (contagem de instruções com callgrind, Art a 620×420): Fighter Jet 54 → 36 M/frame, Grime 45 → 20, Oscilloscope 29 → 6, Phosphor 27 → 8, Hyperdrive 35 → 25, Arctic 30 → 24, Night Drive 24 → 19, OG Towers 50 → 45, Lab Cream 42 → 17, Dolphin → 2. Como: as partes paradas (painéis, mostradores, retículas, tablier) são desenhadas uma vez à resolução real do ecrã; o grão, as scanlines, a vinheta, o nevoeiro e os brilhos são escritos diretamente nos píxeis; as linhas fora do ecrã são descartadas antes de desenhar; o Fighter Jet roda o mundo em meia resolução e duplica-o com um ciclo próprio. A imagem de fundo da página Free chega pronta (escalada e com o véu) do seu thread, em duas imagens reutilizadas, e a interface só a copia.
* **Poucas ordens à placa gráfica**: no Windows e no Mac cada retângulo desenhado é uma ordem à placa, dada pelo thread da interface. Tudo o que é feito de pontos (estereómetro, grelha do osciloscópio, golfinho em repouso) segue agora junto, uma ordem por cor: por imagem, com seis janelas pequenas, de cerca de 860 para 90 (Dolphin em silêncio 2195 → 121; Oscilloscope 1788 → 84). Os animais do Boi Burro que visitam as janelas ao lado são desenhados no thread da cena. O ritmo das imagens segue a hora exata a que o ecrã refresca, e não a hora a que a interface o soube.
* **Sem perda com o tempo**: as animações contam o tempo desde que o plugin abriu (antes contavam desde o arranque do Windows — com dias de uptime as fases perdiam precisão e o movimento ficava aos saltos); fases em vírgula flutuante recomeçam a cada 4,5 h. A qualidade automática do Art volta a tentar a resolução total de tempos a tempos (um pico de outra aplicação já não a deixa baixa para o resto da sessão). Teste de 10 minutos a rodar temas e páginas: tempo por frame estável, memória estável (~100 MB).
* **Standby automático**: sem som, os medidores descansam (menos CPU) e **acordam no bloco de áudio seguinte**; as cenas, as janelas e os menus mantêm sempre o ritmo do ecrã. Também deteta quando o DAW deixa de enviar áudio (“idle”).
* **Reset automático do integrado** sempre que carregas play no DAW (desligável).
* Zero latência, áudio 100 % intocado, suporta processamento em precisão dupla.

### Motor de contexto (“smart alerts”)
A linha de baixo diz-te **o que precisa de atenção agora**, e o bloco correspondente acende:
true peak acima do teto · problemas de fase · short‑term acima do alvo · integrado acima/abaixo do alvo ·
compressão excessiva (PLR baixo) · desequilíbrio L/R. Um clique leva-te ao ecrã que explica o problema.
Um aviso sai assim que deixa de ser verdade (o som baixou, voltou ao centro ou parou). Um pico que tenha passado
o teto fica dito (**PEAKED AT…**) até fazeres reset (`R`): só há **ALL GOOD** se nada passou o teto.

Só afirma o que já mediu: nos primeiros 20 segundos de som diz **MEASURING** e quanto falta (o silêncio não
conta); depois compara com o alvo escolhido. Sem som, loudness, dinâmica e correlação mostram traços em vez de
zeros (o silêncio não tem correlação, largura nem gama dinâmica); o True peak e os níveis mostram `-inf`, que é o
valor real do silêncio.

### Intuitivo
* Clicar num bloco → abre o ecrã que o explica. Duplo clique → reset.
* Botão direito em qualquer ecrã → opções desse ecrã e “mostrar aqui” outro ecrã.
* **Primeira utilização**: um cartão por cima do botão da fonte diz se já está a chegar som e onde se escolhe o que ele ouve; desaparece sozinho. O guia (`H`) tem dez dicas curtas e os atalhos; tooltips em tudo.
* **Janelas pequenas**: os nomes encurtam para formas conhecidas (INTEGRATED → INT) e os números ficam; nenhum texto é cortado a meio.
* Freeze (para todos os ecrãs, incluindo VU, Loudness e BPM & Key; os cartões, os níveis e a mini bar continuam ao vivo), janela redimensionável (guarda o tamanho), página "Lock layout" para não mover nada sem querer.
* Atalhos: `1‑6` páginas · `A` adicionar painel · `L` menu da página · `F` freeze · `R` reset · `M` mini bar · `W` arrumar / conjuntos de janelas destacadas · `T` tema · `G` definições · `H` guia · `D` diagnóstico · `Esc`.

### Precisão (verificado automaticamente — `tests/EngineTests.cpp`)
Casos de teste ao estilo EBU Tech 3341/3342 a 44.1, 48 e 96 kHz: seno 1 kHz −23 dBFS → −23.0 LUFS (±0.05),
gating absoluto/relativo, LRA 10.0 LU, true peak inter‑sample (erro ≤ 0,013 dB de 44,1 a 192 kHz), correlação ±1,
deteção de silêncio, entrada mono. Comparado também com uma implementação independente (ver "Exatidão das medições").
O VST3 passa o **pluginval no nível de rigor máximo (10)**, incluindo os testes do editor.

---

## Instalar

### Opção A — instalador (recomendado)
Em *Actions* → último run → *Artifacts*:

| Sistema | Artifact | O que faz |
|---|---|---|
| **Windows** | `Visualhzr-Installer-Windows` → `Visualhzr-Setup-x.y.z.exe` | Escolhes **VST3** (vai para `C:\Program Files\Common Files\VST3`, a pasta que todos os DAWs leem) e/ou **Standalone** (menu Iniciar + atalho). Opção de copiar o VST3 para mais uma pasta. No fim mostra, para cada DAW encontrado no PC, onde fazer o *rescan*. Desinstala-se em *Definições → Aplicações* |
| **macOS** | `Visualhzr-Installer-macOS` → `.pkg` | Escolhes VST3, AU (Logic/GarageBand) e/ou Standalone |
| **Linux** | `Visualhzr-main-Linux` (zip) | copia `Visualhzr.vst3` para `~/.vst3/`, `Visualhzr.lv2` para `~/.lv2/` |

Os instaladores não estão assinados: no Windows o SmartScreen avisa (*Mais informações → Executar mesmo assim*);
no macOS abre o `.pkg` com clique direito → *Abrir*.

**FL Studio não mostra o plugin?**
1. *Options → Manage plugins* → confirma que `C:\Program Files\Common Files\VST3` está nas pastas → **Find installed plugins** (com *Verify plugins* ligado).
2. O Visualhzr aparece na lista em *Installed → Effects → VST3*. **Clica na estrela ao lado** para o tornar favorito:
   só os favoritos aparecem no menu de efeitos do mixer (ou usa *More plugins...* no slot do mixer).
3. Um `.vst3` no Windows já **é** a DLL (dentro de `Visualhzr.vst3\Contents\x86_64-win\`): não falta nenhum `.dll`.
   Desde esta versão o runtime de C++ vai dentro do plugin (sem depender do Visual C++ Redistributable do PC).

### Opção A2 — zips sem instalador
Também em *Artifacts* (`Visualhzr-main-Windows/macOS/Linux`). Copia para a pasta de plugins:

| Sistema | Formato | Pasta |
|---|---|---|
| Windows | `Visualhzr.vst3` (a pasta inteira) | `C:\Program Files\Common Files\VST3\` |
| macOS | `Visualhzr.component` (AU — Logic, GarageBand) | `~/Library/Audio/Plug-Ins/Components/` |
| macOS | `Visualhzr.vst3` | `~/Library/Audio/Plug-Ins/VST3/` |
| Linux | `Visualhzr.vst3` / `Visualhzr.lv2` | `~/.vst3/` / `~/.lv2/` |

No macOS, como os binários não estão assinados, remove a quarentena uma vez:
```bash
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/Components/Visualhzr.component ~/Library/Audio/Plug-Ins/VST3/Visualhzr.vst3
```

No DAW: re‑scan de plugins e insere o **Visualhzr** no **master** (ou em qualquer pista/bus).
Ableton, FL Studio, Cubase, Studio One, Reaper, Bitwig (VST3) · Logic/GarageBand (AU) · Ardour (LV2).
Pro Tools precisa de AAX (ver abaixo).

### Opção B — compilar localmente
Requisitos: CMake ≥ 3.22 e um compilador C++20 (Xcode no macOS, Visual Studio 2022 no Windows, GCC/Clang no Linux).
O JUCE 9 é descarregado automaticamente.
```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
```
```bash
cmake --build build --config Release --parallel
```
Os plugins ficam em `build/plugins/Visualhzr/Visualhzr_artefacts/Release/`. Com `-DSUITE_COPY_AFTER_BUILD=ON`
são copiados diretamente para as pastas do sistema.

Ferramentas de desenvolvimento (`-DSUITE_BUILD_TOOLS=ON`):
* `VisualhzrTests` — testes de precisão + benchmark de CPU. `VisualhzrTests ficheiro.wav ...` mede ficheiros.
* `Visualhzr Preview` — corre a interface com um sinal sintético (sem placa de som) e grava screenshots:
  `"Visualhzr Preview" --shot ecra.png --view 2 --theme Carbon --split --minibar`

### Testar em uso real
* **[TESTING.md](TESTING.md)** — plano de testes passo a passo (smoke test, precisão, tempo real, situações reais, particularidades de cada DAW).
* **Sinais de referência** — `tools/test-signals/make_test_signals.py` gera 8 WAV com valores esperados conhecidos ([EXPECTED.md](tools/test-signals/EXPECTED.md)); o CI publica-os prontos como artifact `Visualhzr-test-signals`.
* **Diagnóstico no plugin** — tecla **D** mostra um overlay com DAW, formato, sample rate, buffer, fps, custo da UI, carga DSP e quanto demora a pintar as janelas em relação ao tempo que o ecrã dá; **Definições → About → COPY DIAGNOSTICS** copia um relatório para colar no bug report. Se a versão standalone se fechar por uma falha, fica um ficheiro `last-crash.txt` junto às definições (onde parou e os últimos tamanhos das janelas, nada de pessoal) e o mesmo botão inclui-o.
* **Issues** — modelos prontos em português para *Bug* e *Ideia/melhoria*.
* **Releases** — `git tag v0.1.1 && git push --tags` publica automaticamente uma Release com os zips de Windows, macOS e Linux.

---

## Estrutura (pensada para o pack de plugins)

```
CMakeLists.txt              marca, formatos, JUCE, módulos partilhados
modules/suite_core/         ← partilhado por TODOS os plugins do pack
  theme/                    Theme (papéis de cor), ThemeManager (sincronizado entre instâncias/plugins)
  gui/                      LookAndFeel, fontes, widgets, desenho (feixe, ecrã CRT), editor de temas
  realtime/                 ring buffer lock-free, helpers atómicos, balística
resources/fonts/            JetBrains Mono (SIL OFL 1.1)
plugins/Visualhzr/Source/
  PluginProcessor.*         transparente, mede sempre (também em bypass), mini bar
  dsp/MeterEngine.*         thread de áudio: BS.1770-4 / R128, true peak, correlação, históricos
  dsp/VisualAnalyzer.*      thread de UI: FFT, balística, motor de contexto (alertas)
  ui/                       editor, 6 ecrãs, blocos, painéis, mini bar
tools/Preview/              app de preview/screenshots
tools/art/                  os modelos 3D do rover, dos gigantes e das máquinas do portal (Rust) e dos botões (Oscilloscope), e a ferramenta que os fotografa para resources/art
tools/test-signals/         gerador de WAV de referência + valores esperados
tests/                      testes de medição
```
Um novo plugin do pack = nova pasta em `plugins/` que liga `suite_core`; herda automaticamente
temas, look & feel, fontes e o tema ativo do utilizador.

### Formato de tema (`.json`)
Guardado em `~/Library/Application Support/Visualhzr/Themes` (macOS), `%APPDATA%\Visualhzr\Themes` (Windows),
`~/.config/Visualhzr/Themes` (Linux). Cores por papel semântico (`chassis`, `screen`, `beam`, `accent`, `good`,
`warn`, `bad`, `meterLow/Mid/High`, …) + `glow`, `beamWidth`, `persistence`, `cornerRadius`, `scanlines`.
São ficheiros pequenos e partilháveis entre utilizadores.

---

## Se um antivírus bloquear o instalador

O programa não tem assinatura digital e poucas pessoas o descarregaram: alguns antivírus desconfiam só por isso. O que fazer:

1. Ver o **nome da ameaça** que o antivírus mostra. Nomes com *Wacatac*, *ML*, *Heur*, *Gen* ou *Generic* são quase sempre palpites automáticos, não um vírus reconhecido.
2. Enviar o instalador à Microsoft como falso alarme, em <https://www.microsoft.com/en-us/wdsi/filesubmission> (*Software developer* → *Incorrectly detected as malware*). A resposta vale para todos os computadores com Defender, mas só para esse ficheiro: cada versão nova é outro ficheiro. Os outros antivírus têm uma página igual.
3. Sem instalador: descarregar `Visualhzr-main-Windows`, e copiar `VST3\Visualhzr.vst3` para `C:\Program Files\Common Files\VST3`; a app sozinha é só o ficheiro `Standalone\Visualhzr.exe`.

## Licenças e distribuição

| Tema | Situação |
|---|---|
| **JUCE** | Usado sob a licença JUCE (escalão gratuito *Starter*, válido até 20 mil USD de receita anual; acima disso, escalão *Indie* ou *Pro*). |
| **VST 3 SDK** | Licença MIT (Steinberg, desde a versão 3.8): sem contrato; a nota de copyright MIT acompanha o produto. O logótipo VST, se for usado, segue as regras da Steinberg. |
| **Fontes** | JetBrains Mono e Bangers: SIL Open Font License 1.1 (podem ir dentro do produto vendido, com o ficheiro da licença). Planet Kosmos (título): ver *Créditos* — precisa de licença comercial do autor antes da venda, ou de ser substituída por uma fonte com licença livre. |
| **Assinatura de código** | Os instaladores não são assinados: no Windows o SmartScreen avisa na primeira instalação e no macOS o utilizador autoriza a abertura nas Definições. Contra falsos alarmes dos antivírus: o instalador não é comprimido (vê-se o que instala), diz quem o fez, não arranca nada às escondidas nem fecha programas à força, a app não vigia o teclado (o atalho é registado no Windows), e cada versão é analisada pelo Microsoft Defender antes de sair. |
| **Pro Tools (AAX)** | Opcional: conta de programador Avid + SDK AAX (`-DSUITE_AAX_SDK_PATH=...`) + assinatura PACE. |
| **Identidade** | Nome, fabricante e códigos do plugin num só sítio (`CMakeLists.txt` → *Brand identity*); os códigos de fabricante/plugin têm de ser únicos. |

## Exatidão das medições
| Medida | Como é calculada | Verificado por testes |
|---|---|---|
| Loudness M / S / I | ITU-R BS.1770-4 (ponderação K para qualquer sample rate), blocos de 400 ms / 3 s, gating −70 LUFS e −10 LU (EBU R128) | seno 1 kHz −23 dBFS = −23,0 LUFS (±0,1) a 44,1 / 48 / 96 kHz; gating absoluto e relativo |
| LRA | EBU Tech 3342 (blocos de 3 s, gate −70 / −20 LU, percentis 10–95 %) | 20 s a −20 + 20 s a −30 = 10,0 LU |
| True peak | BS.1770-4 anexo 2, mais preciso que o mínimo: grelha uniforme de 8 pontos por amostra a 44,1/48 kHz (4 a 88,2/96, 2 acima), sinc com janela Kaiser plano até ~20 kHz, e cada máximo refinado por uma parábola | seno fs/4 a 45° = 0,00 dBTP; varrimento 0,1–20 kHz a 44,1–192 kHz e frequências presas à grelha (fs/3, fs/4, fs/6, fs/8, em todas as posições entre amostras): erro ≤ 0,013 dB, nunca lê a mais |
| Sample peak / RMS | pico de amostra; RMS verdadeiro (300 ms) — um seno lê o pico −3,01 dB | — |
| VU | retificação + integrador crítico (99 % em 300 ms, IEC 60268-17), calibração AES17 | seno −18 dBFS = 0,0 VU (ref. −18) |
| PLR | true peak máximo − integrated (EBU R128 s1) | — |
| Comparação independente | os 8 sinais de teste + 3 ficheiros "musicais" (ruído rosa com dinâmica, estéreo, rajadas agudas) a 44,1 / 48 / 96 kHz medidos também com `pyloudnorm` (BS.1770-4) e um true peak exato por interpolação em frequência | M, S, Mmax, I e LRA iguais à referência dentro de 0,1 LU; true peak dentro de 0,06 dB do valor exato (0,13 dB num ruído sintético com energia até 24 kHz, acima da banda que a norma pede) |
| Correlação / largura / balanço | correlação de Pearson L/R (300 ms); largura = energia S / (M + S); balanço = energia R/L em dB | mono = +1, fase invertida = −1, ruído não correlacionado ≈ 0, só L = −1 de balanço |
| Espectro | FFT com janela Hann, um seno de 0 dBFS lê 0 dB; leitura do rato interpolada e corrigida (±0,1 dB, ±0,2 Hz); a curva tem uma inclinação de visualização (+4,5 dB/oit. em 1 kHz, regulável) | tons entre bins a 61 Hz, 1 kHz, 1002,9 Hz e 12,3 kHz |
| Osciloscópio / X-Y | com ganho automático o ecrã indica o nível real do topo / do círculo em dBFS | — |
| Waveform | o tracejado do ceiling (dBTP) é avaliado com true peaks | ponto da waveform guarda o true peak |
| BPM | três curvas de ataques (fluxo espectral log a cada ~5,5 ms: abaixo de 200 Hz bombos/808, 200 Hz–5 kHz tarolas/palmas, acima hi-hats, cada uma normalizada — uma palma por compasso não fica afogada nos hi-hats), autocorrelação dos últimos ~10 s; cada andamento de 55 a 220 BPM é pontuado pela repetição no tempo **e no compasso** (4 tempos) e um pouco no meio tempo, com uma ligeira preferência por ~120 BPM que só decide entre oitavas; período refinado nos picos de 1 a 4 períodos e depois ajustado com um "pente" de batidas ao longo de toda a janela; quando o BPM inteiro explica o som tão bem como a estimativa fina, é o inteiro que se mostra (os DAW trabalham em andamentos inteiros); num DAW, se o que se ouve concorda com o andamento do projeto, mostra-se o valor do DAW; metade/dobro indicado quando igualmente provável. (Escolher só a repetição mais forte lia o bombo pontuado do trap — 1,5 tempos — como o tempo: 128 como 85–88) | 27 grooves: trap 128–160 meio-tempo com bombo pontuado, 808, hi-hats em tercinas/semicolcheias e rolls, boom bap, R&B, lo-fi com swing, afro, reggaeton, pop, house, padrões simples a 93–174 BPM e 44,1–96 kHz: todos certos e **exatos** (grooves colocados ao sample como um DAW os renderiza, 86–150 BPM a 44,1 e 48 kHz: o valor inteiro exato; andamentos com meio, 100,5 e 127,5, dentro de ±0,05); drum'n'bass a 174 é mostrado como 87 com 174 como alternativa; ruído constante = confiança baixa. Em duas gravações reais de trap comercial (excertos captados com o REC, não incluídos no repositório): 128,0 e 148,0 |
| Tonalidade | a cada 0,2 s: afinação medida (média circular dos picos face à grelha de 440 Hz); espectro agrupado por semitons de Mi2 a Mi7 nessa afinação (abaixo de ~80 Hz uma janela de 0,34 s não separa semitons e é onde vivem os bombos: fica de fora; até Dó3 só contam notas que se destacam, não o varrimento de um bombo); cada nota "reclama" os seus harmónicos (o 3.º harmónico de uma nota não conta como a quinta acima, o que puxava as tonalidades para a dominante); 45 s de memória; correlação com os 24 perfis de Krumhansl-Kessler; confiança face à melhor tonalidade que não seja a relativa | 22 sinais (músicas sintéticas com bateria/baixo/acordes/melodia em 16 tonalidades e estilos, afinadas a 432 e 445 Hz, e gravações em domínio público): as leituras certas passaram de 44/94 para 116/138, incluindo os casos que falhavam (Dó# menor lido como Sol# menor, Lá menor com bombos lido como Mi menor); afinação medida com erro < 1 cent. Validado também em gravações reais com tonalidade conhecida (dois excertos de trap comercial — Fá# menor, e Sib menor com Réb maior, a relativa, na intro —, Mozart em Dó maior, Vivaldi Sonata 5 em Mi menor, sax tenor em Mib maior e Ré menor harmónico — este afinado 34 cents abaixo): todas certas. Testado ainda em trap com 808 dominante e distorcido e em modo dórico (Sib, Fá#, Dó): certos. Os erros que restam são progressões que soam tanto à relativa como à tonalidade (ex.: Fm–Db–Ab–Eb, as mesmas notas de Láb maior), um modo diferente sobre a mesma escala (Lá dórico = notas de Sol maior) e 808 extremamente distorcido (o 3.º harmónico puxa para a dominante) — por isso a relativa é sempre mostrada, e a relativa ou o modo paralelo (ex.: Fá# menor / Fá# maior) são marcados "as likely" quando encaixam quase tão bem. Para testar com música tua: `VisualhzrTests --keyscan ficheiro.wav` |

## Créditos
* Fonte: JetBrains Mono — SIL Open Font License 1.1 (`resources/fonts/OFL.txt`).
* Fonte BD: Bangers — SIL Open Font License 1.1 (`resources/fonts/Bangers-OFL.txt`).
* Fonte do título: **Planet Kosmos**, por Mads Rydahl (The Planet, http://www.planet.dk/). Gratuita para uso não comercial; o uso comercial pede a licença "CD-ware" do autor (enviar-lhe um CD; licença pessoal, intransmissível e perpétua) e, como o ficheiro está marcado "embutir restrito", autorização para a embutir no plugin — ver `resources/fonts/PlanetKosmos-LICENSE-NOTES.txt`. Em alternativa, substituí-la por uma fonte OFL. O ícone gera-se a partir da fonte do título com `python3 tools/icon/make_icon.py`.
* Framework: JUCE 9 (licença JUCE). VST 3 SDK © Steinberg Media Technologies GmbH, licença MIT.
* Marcas: VST é marca registada da Steinberg Media Technologies GmbH; Audio Units, macOS e Logic Pro são marcas da Apple Inc.; Windows é marca da Microsoft Corporation; AAX e Pro Tools são marcas da Avid Technology; os restantes nomes de programas (FL Studio, Ableton Live, Cubase, Reaper, …) pertencem aos seus donos e aparecem só para indicar compatibilidade. O Visualhzr não é afiliado nem aprovado por nenhum deles.
* **Versão**: `0.1.<n.º do build>` — aparece no ecrã de arranque, no título da janela do Standalone e no nome do instalador (`Visualhzr-Setup-0.1.<n>.exe`). O instalador avisa se fores instalar uma versão mais antiga por cima de uma mais recente.

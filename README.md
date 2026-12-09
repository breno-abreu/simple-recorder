# Simple Recorder

Gravador de áudio minimalista de uma faixa, em C++ (Windows).

## Compilar

Requisitos: Visual Studio 2022+ com "Desenvolvimento para desktop com C++" (já traz CMake, Ninja e vcpkg).

```
build.bat
```

Cada build atualiza a **versão de release** em `release\SimpleRecorder.exe`. É um arquivo único, com fontes e ícones embutidos e sem DLLs, então dá para copiar para qualquer lugar. A versão aparece na barra de status e em Propriedades → Detalhes do arquivo, e é definida em `CMakeLists.txt`.

## Uso

| Ação | Como |
|---|---|
| Gravar / parar | **R** (grava a partir do cursor, sobrescrevendo o que houver ali) |
| Tocar / pausar | **Espaço** |
| Ir ao início / fim | **Home** / **End** |
| Selecionar | Clicar e arrastar na faixa (Shift+clique estende). Um clique na barra do clipe seleciona a faixa inteira |
| Apagar seleção | **Delete** (deixa silêncio) · **Shift+Delete** (apaga e junta) |
| Mover a faixa no tempo | Arrastar a barra do clipe (ou Alt+arrastar), ou **← →** (10 ms; com Shift, 100 ms) |
| Volume da faixa | Fader de −∞ a +24 dB. Duplo clique volta a 0 dB; Ctrl+arrastar faz ajuste fino; a roda do mouse muda 0,5 dB |
| Zoom | Ctrl ou Alt + roda do mouse, Ctrl+= / Ctrl+- e Ctrl+0 (ajustar à tela) |
| Altura da faixa | Arraste a borda de baixo da faixa (duplo clique volta ao padrão). A altura fica salva e vale para os próximos projetos |
| Desfazer / refazer | Ctrl+Z / Ctrl+Y |
| Novo / abrir / salvar / exportar | Ctrl+N (pergunta o nome do projeto) / Ctrl+O / Ctrl+S (Ctrl+Shift+S = salvar como) / Ctrl+E |

**Medidores:** IN mostra a entrada crua; OUT mostra o sinal depois do fader (na reprodução, o que está tocando). O LED **CLIP** fica laranja acima de −3 dBFS e vermelho (travado) quando passa de 0 dBFS. Clique nele para limpar. Com o volume acima de 0 dB, a forma de onda fica vermelha nos trechos que vão clipar.

**Entrada:** se a Roland TRI-CAPTURE estiver conectada, ela é escolhida automaticamente. Em "Canais" dá para gravar em estéreo (1+2) ou só a entrada 1 ou 2 (em mono, nos dois lados).

**Projeto (`.srproj`):** arquivo binário com o áudio em 32-bit float sem perdas, mais o volume, a posição da faixa, as entradas e a visualização.

**Exportar (Ctrl+E):** abre um menu onde você só escolhe **WAV** (24-bit, 48 kHz, estéreo, sem perdas) ou **MP3** (320 kbps, 48 kHz, estéreo). A exportação vai de 0:00 até o fim da faixa, com o volume do fader aplicado. O formato escolhido fica salvo para a próxima vez.

## Bibliotecas e licenças (todas livres para uso pessoal)

| Componente | Licença |
|---|---|
| [miniaudio](https://miniaud.io) (áudio, WASAPI) | Domínio público / MIT-0 |
| [Dear ImGui](https://github.com/ocornut/imgui) (interface) | MIT |
| [LAME](https://lame.sourceforge.io) (MP3, via vcpkg) | LGPL. As patentes do MP3 expiraram em 2017 |
| [Font Awesome Free 6](https://fontawesome.com) (ícones) | SIL OFL 1.1 (fonte) / CC BY 4.0 (ícones) |
| [Inter](https://rsms.me/inter/) (fonte do texto) | SIL OFL 1.1 |
| [IconFontCppHeaders](https://github.com/juliettef/IconFontCppHeaders) | zlib |

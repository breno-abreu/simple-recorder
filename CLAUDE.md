# Simple Recorder — regras do projeto

- Idioma: responder e escrever textos da interface em português do Brasil.
- **Release sempre atualizada:** depois de QUALQUER alteração no código ou nos assets:
  1. aumentar a versão em `CMakeLists.txt` (`project(... VERSION x.y.z ...)`): patch para correções, minor para recursos novos;
  2. rodar `build.bat`. O build copia sozinho o executável para `release/SimpleRecorder.exe`;
  3. conferir se o build terminou sem erros antes de dizer que a tarefa acabou.
- O `.exe` é um arquivo único: as fontes e os ícones ficam embutidos via `src/app.rc.in`, e não há DLLs (runtime estático + LAME estático).
- Ícone do app: o desenho fica em `assets/icon/app-icon.svg` (opção "J6d": fita com dois carretéis, desenho branco sobre fundo preto). Se mudar o desenho, atualize também `assets/icon/make_icon.ps1` e rode-o para gerar de novo o `app.ico` (16 a 256 px).
- Tema: só o tema claro, sem opção de trocar (decisão do usuário). Cores sempre pela paleta `C::` em `src/App.cpp`, nunca `IM_COL32` fixo na interface.
- Preferências globais (ex.: altura da faixa) ficam em `%APPDATA%\SimpleRecorder\settings.ini`.
- Escopo: uma faixa só, sem metrônomo e sem efeitos, a menos que o usuário peça.

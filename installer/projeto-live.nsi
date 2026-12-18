; somun: instalador para Windows (antes "Projeto Live"; etapa 8).
;
; 14/12 (ela): TRÊS instaladores saem deste mesmo arquivo, pelo /DTIPO= do makensis:
;   completo - somun live + somun tela (o de sempre; na Release continua "ProjetoLive-Instalador.exe")
;   live     - só o somun live  ("somun-live-instalador.exe")
;   tela     - só o somun tela  ("somun-tela-instalador.exe")
; Todos usam a mesma pasta e a mesma entrada em "Aplicativos" do Windows: cada um só mexe na parte
; dele (pastas OBS ou Projecao, atalhos e regra do firewall), então instalar um não apaga o outro.
; A atualização automática de cada app vê o que está na pasta e baixa o instalador certo.
;
; Desenho B (escolhido por ela 14/12): tudo escuro, as palavras-ícone (live./tela.) e o logo na faixa
; da esquerda (imagens geradas por installer/somun-instalador-imagens.py).
;
; Também:
;   - libera o app no firewall do Windows (redes privadas), para a pergunta "permitir rede" não
;     aparecer no meio do culto;
;   - cria os atalhos (menu Iniciar e área de trabalho);
;   - (somun live) confere o componente da Apple para o iPhone pelo cabo USB e avisa se faltar.
;
; ATENÇÃO: este arquivo é salvo em UTF-8 COM BOM. Sem o BOM o NSIS lê como ANSI e os acentos saem
; quebrados ("transmissÃ£o", visto por ela no instalador 329).
;
; Montado pelo workflow .github/workflows/projeto-live-instalador.yaml, que deixa os arquivos em
; installer\stage\obs e installer\stage\projecao antes de chamar o makensis.

Unicode true
ManifestDPIAware true
SetCompressor /SOLID lzma

!include "MUI2.nsh"
!include "LogicLib.nsh"
!include "x64.nsh"
!include "WinMessages.nsh"

!ifndef VERSION
!define VERSION "0.0.0"
!endif

; Número da montagem (sempre maior que a anterior): a atualização automática compara com o
; somun-versao.json das Releases (veja plugins/projeto-live/updater.cpp).
!ifndef NUMERO
!define NUMERO "0"
!endif

!ifndef TIPO
!define TIPO "completo"
!endif

!if "${TIPO}" == "completo"
	!define TEM_LIVE
	!define TEM_TELA
	!define PRODUCT "somun"
	!define ARQUIVO "somun-instalador"
	!define ICONE "somun-live.ico"
!else if "${TIPO}" == "live"
	!define TEM_LIVE
	!define PRODUCT "somun live"
	!define ARQUIVO "somun-live-instalador"
	!define ICONE "somun-live.ico"
!else if "${TIPO}" == "tela"
	!define TEM_TELA
	!define PRODUCT "somun tela"
	!define ARQUIVO "somun-tela-instalador"
	!define ICONE "somun-tela.ico"
!else
	!error "TIPO tem de ser completo, live ou tela"
!endif

!define PRODUCT_VELHO "Projeto Live"
; A chave do registro continua "ProjetoLive": é por ela que o instalador acha a instalação que já existe.
!define UNINSTALL_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\ProjetoLive"
!define MENU "$SMPROGRAMS\somun"
!define OBS_EXE "$INSTDIR\OBS\bin\64bit\obs64.exe"
; 14/12: o .exe do somun tela deixou de se chamar FreeShow.exe (o antigo ainda vale para achar instalações velhas)
!define PROJECTION_EXE "$INSTDIR\Projecao\somun-tela.exe"
!define PROJECTION_EXE_VELHO "$INSTDIR\Projecao\FreeShow.exe"
; App "Dispositivos Apple" (traz o serviço que o iPhone usa pelo cabo).
!define APPLE_DEVICES_URL "https://apps.microsoft.com/detail/9np83lwlpz9k"

Name "${PRODUCT}"
Caption "Instalação do ${PRODUCT}"
OutFile "${ARQUIVO}-${VERSION}.exe"
InstallDir "$PROGRAMFILES64\somun"
InstallDirRegKey HKLM "${UNINSTALL_KEY}" "InstallLocation"
RequestExecutionLevel admin
BrandingText " "
ShowInstDetails nevershow
ShowUninstDetails nevershow

; ---------- Desenho B: tudo escuro ----------
!define MUI_ICON "${ICONE}"
!define MUI_UNICON "${ICONE}"
!define MUI_BGCOLOR "141414"
!define MUI_TEXTCOLOR "F2F2F2"
!define MUI_WELCOMEFINISHPAGE_BITMAP "imagens\lado-${TIPO}.bmp"
!define MUI_UNWELCOMEFINISHPAGE_BITMAP "imagens\lado-${TIPO}.bmp"
!define MUI_HEADERIMAGE
!define MUI_HEADERIMAGE_BITMAP "imagens\topo-${TIPO}.bmp"
!define MUI_HEADERIMAGE_UNBITMAP "imagens\topo-${TIPO}.bmp"
!define MUI_HEADERIMAGE_RIGHT
!define MUI_INSTFILESPAGE_COLORS "F2F2F2 141414"
!define MUI_INSTFILESPAGE_PROGRESSBAR "smooth"
!define MUI_CUSTOMFUNCTION_GUIINIT Escuro
!define MUI_CUSTOMFUNCTION_UNGUIINIT un.Escuro
!define MUI_ABORTWARNING

!define MUI_WELCOMEPAGE_TITLE "${PRODUCT}"
!ifdef TEM_LIVE & TEM_TELA
	!define MUI_WELCOMEPAGE_TEXT "somun live · transmissão, câmeras de celular, tela vertical$\r$\nsomun tela · letras, Bíblia, vídeos no telão$\r$\n$\r$\nFeche o somun live e o somun tela antes de continuar."
!else ifdef TEM_LIVE
	!define MUI_WELCOMEPAGE_TEXT "Transmissão, câmeras de celular, tela vertical.$\r$\n$\r$\nFeche o somun live antes de continuar."
!else
	!define MUI_WELCOMEPAGE_TEXT "Letras, Bíblia, vídeos no telão.$\r$\n$\r$\nFeche o somun tela antes de continuar."
!endif
!define MUI_PAGE_CUSTOMFUNCTION_SHOW BotaoInstalar
!insertmacro MUI_PAGE_WELCOME

!define MUI_PAGE_HEADER_TEXT "Instalando"
!define MUI_PAGE_HEADER_SUBTEXT "${PRODUCT}"
!define MUI_PAGE_CUSTOMFUNCTION_SHOW EscuroInstalando
!insertmacro MUI_PAGE_INSTFILES

!define MUI_FINISHPAGE_TITLE "Pronto."
!define MUI_FINISHPAGE_TEXT " "
!ifdef TEM_LIVE
	; Abre pela função: o live precisa começar dentro da pasta dele (bin\64bit), senão não acha os
	; textos ("Failed to find locale/en-US.ini").
	!define MUI_FINISHPAGE_RUN
	!define MUI_FINISHPAGE_RUN_FUNCTION AbrirLive
	!define MUI_FINISHPAGE_RUN_TEXT "Abrir o somun live"
!else
	!define MUI_FINISHPAGE_RUN "${PROJECTION_EXE}"
	!define MUI_FINISHPAGE_RUN_TEXT "Abrir o somun tela"
!endif
!define MUI_FINISHPAGE_BUTTON "Concluir"
!define MUI_PAGE_CUSTOMFUNCTION_SHOW EscuroFim
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "PortugueseBR"

; A janela por fora (atrás dos botões) e o topo das telas do meio, escuros.
!macro EscuroJanela
	SetCtlColors $HWNDPARENT "F2F2F2" "141414"
	GetDlgItem $0 $HWNDPARENT 1034 ; fundo do topo
	SetCtlColors $0 "F2F2F2" "1C1C1C"
	GetDlgItem $0 $HWNDPARENT 1037 ; título do topo
	SetCtlColors $0 "F2F2F2" "1C1C1C"
	GetDlgItem $0 $HWNDPARENT 1038 ; subtítulo do topo
	SetCtlColors $0 "A8A8A8" "1C1C1C"
	GetDlgItem $0 $HWNDPARENT 1028 ; texto de marca (vazio)
	SetCtlColors $0 "8C8C8C" "141414"
	GetDlgItem $0 $HWNDPARENT 1256
	SetCtlColors $0 "8C8C8C" "141414"
!macroend

Function Escuro
	!insertmacro EscuroJanela
FunctionEnd

Function un.Escuro
	!insertmacro EscuroJanela
FunctionEnd

Function BotaoInstalar
	GetDlgItem $0 $HWNDPARENT 1
	SendMessage $0 ${WM_SETTEXT} 0 "STR:Instalar"
	GetDlgItem $0 $HWNDPARENT 2
	SendMessage $0 ${WM_SETTEXT} 0 "STR:Cancelar"
FunctionEnd

Function EscuroInstalando
	FindWindow $1 "#32770" "" $HWNDPARENT
	SetCtlColors $1 "F2F2F2" "141414"
	GetDlgItem $0 $1 1006 ; o que está sendo feito
	SetCtlColors $0 "A8A8A8" "141414"
	GetDlgItem $0 $1 1004 ; barra de progresso: branca sobre cinza (sem o tema do Windows para aceitar a cor)
	System::Call 'UxTheme::SetWindowTheme(p r0, w " ", w " ")'
	SendMessage $0 0x0409 0 0xFFFFFF ; PBM_SETBARCOLOR
	SendMessage $0 0x2001 0 0x232323 ; PBM_SETBKCOLOR
FunctionEnd

Function EscuroFim
	; a caixinha "Abrir o ..." sem o tema do Windows (com o tema o texto fica preto no fundo preto)
	System::Call 'UxTheme::SetWindowTheme(p $mui.FinishPage.Run, w " ", w " ")'
	SetCtlColors $mui.FinishPage.Run "F2F2F2" "141414"
FunctionEnd

Var PASTA_VELHA
Var TELA_EXE

Function .onInit
	${IfNot} ${RunningX64}
		MessageBox MB_ICONSTOP "O ${PRODUCT} precisa do Windows de 64 bits."
		Abort
	${EndIf}
	SetRegView 64
	; Atalhos para todos os usuários do computador.
	SetShellVarContext all
	; Instalação que já existe: fica no mesmo lugar (é lá que o outro app pode estar, e a
	; atualização automática abre o app de novo por esse caminho). Só a pasta antiga "Projeto Live",
	; com o instalador aberto à mão, muda para a nova e é apagada no fim.
	ReadRegStr $0 HKLM "${UNINSTALL_KEY}" "InstallLocation"
	${If} $0 != ""
		StrCpy $INSTDIR $0
	${EndIf}
	${IfNot} ${Silent}
	${AndIf} $INSTDIR == "$PROGRAMFILES64\${PRODUCT_VELHO}"
		StrCpy $PASTA_VELHA $INSTDIR
		StrCpy $INSTDIR "$PROGRAMFILES64\somun"
	${EndIf}
FunctionEnd

Function un.onInit
	SetRegView 64
	SetShellVarContext all
FunctionEnd

; Atualização automática (instalador rodando escondido, /S): fecha o programa com calma (como o X
; da janela) e espera até 30 s; só força no fim.
!macro CloseApp IMAGE
	nsExec::Exec 'taskkill /IM ${IMAGE}'
	Pop $0
	StrCpy $1 0
	${Do}
		nsExec::ExecToStack 'cmd /d /c tasklist /FI "IMAGENAME eq ${IMAGE}" /NH | find /I "${IMAGE}"'
		Pop $0
		Pop $2
		${If} $0 != 0
			${Break}
		${EndIf}
		${If} $1 >= 30
			nsExec::Exec 'taskkill /F /IM ${IMAGE}'
			Pop $0
			Sleep 1000
			${Break}
		${EndIf}
		Sleep 1000
		IntOp $1 $1 + 1
	${Loop}
!macroend

; Regra do firewall: entrada liberada só em redes privadas e de domínio (a rede da igreja).
!macro FirewallRule NAME EXE
	nsExec::Exec 'netsh advfirewall firewall delete rule name="${NAME}"'
	Pop $0
	nsExec::Exec 'netsh advfirewall firewall add rule name="${NAME}" dir=in action=allow program="${EXE}" enable=yes profile=private,domain'
	Pop $0
!macroend

!macro Apagar NOME
	nsExec::Exec 'netsh advfirewall firewall delete rule name="${NOME}"'
	Pop $0
!macroend

; Câmera virtual própria do somun ("somun live" no Meet/Zoom): registra (ou, com /u, tira) as duas
; versões da peça (64 e 32 bits). Sem isso o Meet usava a câmera virtual do OBS comum.
; A peça fica em OBS\core\win-dshow\data (OBS 33+) ou, antes, em OBS\data\obs-plugins\win-dshow.
!macro CameraVirtualEm DIR OPCAO
	${If} ${FileExists} "${DIR}\obs-virtualcam-module64.dll"
		${If} ${FileExists} "$WINDIR\Sysnative\regsvr32.exe"
			nsExec::Exec '"$WINDIR\Sysnative\regsvr32.exe" /s ${OPCAO} "${DIR}\obs-virtualcam-module64.dll"'
		${Else}
			nsExec::Exec '"$SYSDIR\regsvr32.exe" /s ${OPCAO} "${DIR}\obs-virtualcam-module64.dll"'
		${EndIf}
	${EndIf}
	${If} ${FileExists} "${DIR}\obs-virtualcam-module32.dll"
		nsExec::Exec '"$SYSDIR\regsvr32.exe" /s ${OPCAO} "${DIR}\obs-virtualcam-module32.dll"'
	${EndIf}
!macroend
!macro CameraVirtual OPCAO
	!insertmacro CameraVirtualEm "$INSTDIR\OBS\core\win-dshow\data" "${OPCAO}"
	!insertmacro CameraVirtualEm "$INSTDIR\OBS\data\obs-plugins\win-dshow" "${OPCAO}"
!macroend

; 16/12: a câmera virtual aberta no Chrome/Meet/Zoom prende a peça e o instalador parava com
; "Erro ao abrir o arquivo pra gravação". Peça presa não se apaga, mas se muda de nome: vai para
; $INSTDIR\velho e sai no próximo instalador (quando já não estiver presa).
!macro TirarPresa ARQ SUFIXO
	${If} ${FileExists} "${ARQ}"
		Delete "${ARQ}"
		${If} ${FileExists} "${ARQ}"
			CreateDirectory "$INSTDIR\velho"
			System::Call 'kernel32::GetTickCount()i.r9'
			Rename "${ARQ}" "$INSTDIR\velho\$9-${SUFIXO}.dll"
		${EndIf}
	${EndIf}
!macroend

Section "somun" SecMain
	SectionIn RO

	; Pasta antiga "Projeto Live": o que estiver lá vem junto para a pasta nova antes de ela sair,
	; para o instalador de um app só não deixar o outro para trás.
	${If} $PASTA_VELHA != ""
		CreateDirectory "$INSTDIR"
		!ifndef TEM_LIVE
			${If} ${FileExists} "$PASTA_VELHA\OBS\bin\64bit\obs64.exe"
				Rename "$PASTA_VELHA\OBS" "$INSTDIR\OBS"
				CopyFiles /SILENT "$PASTA_VELHA\somun-live.ico" "$INSTDIR"
			${EndIf}
		!endif
		!ifndef TEM_TELA
			${If} ${FileExists} "$PASTA_VELHA\Projecao\*.exe"
				Rename "$PASTA_VELHA\Projecao" "$INSTDIR\Projecao"
			${EndIf}
		!endif
	${EndIf}

	!ifdef TEM_LIVE
		${If} ${Silent}
			!insertmacro CloseApp "obs64.exe"
		${EndIf}
		RMDir /r "$INSTDIR\velho"
		!insertmacro TirarPresa "$INSTDIR\OBS\core\win-dshow\data\obs-virtualcam-module64.dll" "a64"
		!insertmacro TirarPresa "$INSTDIR\OBS\core\win-dshow\data\obs-virtualcam-module32.dll" "a32"
		!insertmacro TirarPresa "$INSTDIR\OBS\data\obs-plugins\win-dshow\obs-virtualcam-module64.dll" "b64"
		!insertmacro TirarPresa "$INSTDIR\OBS\data\obs-plugins\win-dshow\obs-virtualcam-module32.dll" "b32"
		; Versão antiga sai antes (arquivos que não existem mais na versão nova).
		RMDir /r "$INSTDIR\OBS"
		SetOutPath "$INSTDIR\OBS"
		File /r "stage\obs\*.*"
	!endif
	!ifdef TEM_TELA
		${If} ${Silent}
			!insertmacro CloseApp "FreeShow.exe"
			!insertmacro CloseApp "somun-tela.exe"
		${EndIf}
		RMDir /r "$INSTDIR\Projecao"
		SetOutPath "$INSTDIR\Projecao"
		File /r "stage\projecao\*.*"
	!endif

	; Pasta, menu e regras antigas ("Projeto Live", e o menu "somun live" de antes do 14/12).
	${If} $PASTA_VELHA != ""
		RMDir /r "$PASTA_VELHA"
	${EndIf}
	RMDir /r "$SMPROGRAMS\${PRODUCT_VELHO}"
	!insertmacro Apagar "Projeto Live (OBS)"
	!insertmacro Apagar "Projeto Live (Projeção)"
	Delete "$DESKTOP\Projeto Live (OBS).lnk"
	Delete "$DESKTOP\Projeto Live (Projeção).lnk"
	${If} ${FileExists} "$SMPROGRAMS\somun live\*.*"
		RMDir /r "$SMPROGRAMS\somun live"
	${EndIf}

	CreateDirectory "${MENU}"
	SetOutPath "$INSTDIR"
	File "somun-live.ico"
	File "somun-tela.ico"

	; O somun tela que está na pasta (o novo, ou um antigo ainda com o nome FreeShow.exe).
	StrCpy $TELA_EXE ""
	${If} ${FileExists} "${PROJECTION_EXE}"
		StrCpy $TELA_EXE "${PROJECTION_EXE}"
	${ElseIf} ${FileExists} "${PROJECTION_EXE_VELHO}"
		StrCpy $TELA_EXE "${PROJECTION_EXE_VELHO}"
	${EndIf}

	; Atalhos e firewall de cada app que está na pasta (o que veio agora e o que já estava).
	${If} ${FileExists} "${OBS_EXE}"
		; a pasta de trabalho do OBS precisa ser a do obs64.exe
		SetOutPath "$INSTDIR\OBS\bin\64bit"
		CreateShortcut "${MENU}\somun live.lnk" "${OBS_EXE}" "" "$INSTDIR\somun-live.ico" 0
		CreateShortcut "$DESKTOP\somun live.lnk" "${OBS_EXE}" "" "$INSTDIR\somun-live.ico" 0
		!insertmacro FirewallRule "somun live" "${OBS_EXE}"
		!insertmacro CameraVirtual ""
	${EndIf}
	${If} $TELA_EXE != ""
		SetOutPath "$INSTDIR\Projecao"
		CreateShortcut "${MENU}\somun tela.lnk" "$TELA_EXE" "" "$INSTDIR\somun-tela.ico" 0
		CreateShortcut "$DESKTOP\somun tela.lnk" "$TELA_EXE" "" "$INSTDIR\somun-tela.ico" 0
		!insertmacro FirewallRule "somun tela" "$TELA_EXE"
	${EndIf}
	SetOutPath "$INSTDIR"
	CreateShortcut "${MENU}\Desinstalar o somun.lnk" "$INSTDIR\Desinstalar.exe"

	; Número desta versão (a atualização automática compara com o das Releases).
	FileOpen $0 "$INSTDIR\somun-versao.txt" w
	FileWrite $0 "${NUMERO}"
	FileClose $0

	WriteUninstaller "$INSTDIR\Desinstalar.exe"
	${If} ${FileExists} "${OBS_EXE}"
	${AndIf} $TELA_EXE != ""
		WriteRegStr HKLM "${UNINSTALL_KEY}" "DisplayName" "somun live e somun tela"
		WriteRegStr HKLM "${UNINSTALL_KEY}" "DisplayIcon" "$INSTDIR\somun-live.ico"
	${ElseIf} ${FileExists} "${OBS_EXE}"
		WriteRegStr HKLM "${UNINSTALL_KEY}" "DisplayName" "somun live"
		WriteRegStr HKLM "${UNINSTALL_KEY}" "DisplayIcon" "$INSTDIR\somun-live.ico"
	${Else}
		WriteRegStr HKLM "${UNINSTALL_KEY}" "DisplayName" "somun tela"
		WriteRegStr HKLM "${UNINSTALL_KEY}" "DisplayIcon" "$INSTDIR\somun-tela.ico"
	${EndIf}
	WriteRegStr HKLM "${UNINSTALL_KEY}" "DisplayVersion" "${VERSION}"
	WriteRegStr HKLM "${UNINSTALL_KEY}" "Publisher" "somun"
	WriteRegStr HKLM "${UNINSTALL_KEY}" "InstallLocation" "$INSTDIR"
	WriteRegStr HKLM "${UNINSTALL_KEY}" "UninstallString" '"$INSTDIR\Desinstalar.exe"'
	WriteRegDWORD HKLM "${UNINSTALL_KEY}" "NoModify" 1
	WriteRegDWORD HKLM "${UNINSTALL_KEY}" "NoRepair" 1
SectionEnd

; iPhone pelo cabo: precisa do serviço da Apple ("Apple Mobile Device Service"), que vem com o app
; "Dispositivos Apple" (ou com o iTunes do site da Apple).
!ifdef TEM_LIVE
Function AbrirLive
	SetOutPath "$INSTDIR\OBS\bin\64bit"
	Exec '"${OBS_EXE}"'
	SetOutPath "$INSTDIR"
FunctionEnd
!endif

Function .onInstSuccess
	!ifdef TEM_LIVE
		nsExec::Exec 'sc query "Apple Mobile Device Service"'
		Pop $0
		${If} $0 != 0
			MessageBox MB_YESNO|MB_ICONINFORMATION "Para usar o iPhone como câmera pelo CABO USB, o Windows precisa do app $\"Dispositivos Apple$\" (da Microsoft Store).$\r$\n$\r$\nPelo Wi-Fi funciona sem ele.$\r$\n$\r$\nAbrir a página para instalar agora?" /SD IDNO IDNO skip
			ExecShell "open" "${APPLE_DEVICES_URL}"
		skip:
		${EndIf}
	!endif
FunctionEnd

; Desinstalar tira tudo o que está na pasta (somun live e somun tela).
Section "Uninstall"
	!insertmacro Apagar "somun live"
	!insertmacro Apagar "somun tela"
	!insertmacro Apagar "Projeto Live (OBS)"
	!insertmacro Apagar "Projeto Live (Projeção)"

	Delete "$DESKTOP\Projeto Live (OBS).lnk"
	Delete "$DESKTOP\somun live.lnk"
	Delete "$DESKTOP\Projeto Live (Projeção).lnk"
	Delete "$DESKTOP\somun tela.lnk"
	RMDir /r "${MENU}"
	RMDir /r "$SMPROGRAMS\somun live"
	RMDir /r "$SMPROGRAMS\${PRODUCT_VELHO}"
	!insertmacro CameraVirtual "/u"
	RMDir /r "$INSTDIR\OBS"
	RMDir /r "$INSTDIR\Projecao"
	RMDir /r "$INSTDIR\velho"
	Delete "$INSTDIR\Desinstalar.exe"
	Delete "$INSTDIR\somun-versao.txt"
	Delete "$INSTDIR\somun-live.ico"
	Delete "$INSTDIR\somun-tela.ico"
	RMDir "$INSTDIR"
	DeleteRegKey HKLM "${UNINSTALL_KEY}"
	; As configurações (cenas, perfis, músicas) ficam na pasta do usuário e não são apagadas.
SectionEnd

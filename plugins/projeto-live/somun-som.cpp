/*
 * somun live — motor do som (veja somun-som.h). Pedido 05, etapa 1 (03/12/2026).
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 */

#include "somun-som.h"
#include "phone-source.h"
#include "somun-style.h"

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <util/platform.h>

#ifdef _WIN32
#include <windows.h>
#endif

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace {

#define ARQUIVO "somun-som.json"
#define ASIO_ID "asio_input_capture"

#define PROGRAMA_ID "wasapi_process_output_capture"

struct CanalDaPlaca {
	obs_source_t *fonte = nullptr;
	int entrada = 0;
	int entrada2 = -1; /* 09/12, pedido 08: o par em estéreo (ex.: 17-18); -1 = mono */
	int saida = 0;     /* canal de saída do OBS (32..63) */
};

struct Placa {
	std::string driver;
	std::vector<CanalDaPlaca> canais;
	std::vector<std::string> entradas; /* 09/12: os nomes das entradas da placa (o driver diz) */
};

/* 09/12, pedido 08 etapa 2: "Som de um programa" (captura do som de um aplicativo), também nos canais 32–63 */
struct Programa {
	obs_source_t *fonte = nullptr;
	int saida = 0;
};

std::mutex placasMutex;
std::vector<Placa> placas;
std::vector<Programa> programas;
bool carregado = false;

int canalLivre()
{
	for (int ch = PL_SOM_PRIMEIRO_CANAL; ch <= PL_SOM_ULTIMO_CANAL; ch++) {
		obs_source_t *f = obs_get_output_source(ch);
		if (!f) {
			return ch;
		}
		obs_source_release(f);
	}
	return -1;
}

obs_data_t *ajustesDaEntrada(const char *driver, int entrada, int entrada2 = -1)
{
	obs_data_t *s = obs_data_create();
	obs_data_set_string(s, "device_name", driver);
	/* mono: a mesma entrada nos dois lados (o canal fica no meio, como uma mesa); estéreo: uma em cada lado */
	obs_data_set_int(s, "OBS.Channels.0", entrada);
	obs_data_set_int(s, "OBS.Channels.1", entrada2 >= 0 ? entrada2 : entrada);
	for (int i = 2; i < 8; i++) {
		char key[32];
		snprintf(key, sizeof(key), "OBS.Channels.%d", i);
		obs_data_set_int(s, key, -1);
	}
	return s;
}

/* quantas entradas a placa tem e o nome de cada uma (pela lista da própria fonte ASIO) */
std::vector<std::string> entradasDa(obs_source_t *fonte)
{
	std::vector<std::string> nomes;
	obs_properties_t *props = obs_source_properties(fonte);
	obs_property_t *p = props ? obs_properties_get(props, "OBS.Channels.0") : nullptr;
	if (p) {
		size_t n = obs_property_list_item_count(p);
		for (size_t i = 0; i < n; i++) {
			if (obs_property_list_item_int(p, i) >= 0) {
				nomes.push_back(obs_property_list_item_name(p, i));
			}
		}
	}
	obs_properties_destroy(props);
	return nomes;
}

std::string numeroDoCanal(int entrada, int entrada2)
{
	std::string n = std::to_string(entrada + 1);
	if (entrada2 >= 0) {
		n += "-" + std::to_string(entrada2 + 1);
	}
	return n;
}

std::string nomeDoCanal(const char *driver, int entrada, int entrada2 = -1)
{
	char curto[128];
	pl_som_nome_curto(driver, curto, sizeof(curto));
	return std::string(curto) + " · " + numeroDoCanal(entrada, entrada2);
}

void soltarCanal(CanalDaPlaca &c)
{
	if (c.saida > 0) {
		obs_source_t *atual = obs_get_output_source(c.saida);
		if (atual == c.fonte) {
			obs_set_output_source(c.saida, nullptr);
		}
		obs_source_release(atual);
	}
	obs_source_release(c.fonte);
	c.fonte = nullptr;
}

void soltar(Placa &p)
{
	for (CanalDaPlaca &c : p.canais) {
		soltarCanal(c);
	}
	p.canais.clear();
}

template<class T> void pendurar(T &c)
{
	c.saida = canalLivre();
	if (c.saida > 0) {
		obs_set_output_source(c.saida, c.fonte);
	} else {
		blog(LOG_WARNING, "[somun som] sem canal de saída livre para %s", obs_source_get_name(c.fonte));
	}
}

/* quantas entradas a placa tem (abre o driver um instante) */
std::vector<std::string> perguntarEntradas(const char *driver)
{
	obs_data_t *s = ajustesDaEntrada(driver, 0);
	obs_source_t *teste = obs_source_create_private(ASIO_ID, "somun: entradas da placa", s);
	obs_data_release(s);
	std::vector<std::string> nomes = teste ? entradasDa(teste) : std::vector<std::string>();
	obs_source_release(teste);
	return nomes;
}

std::string caminho()
{
	char *dir = obs_module_config_path("");
	if (dir) {
		os_mkdirs(dir);
		bfree(dir);
	}
	char *p = obs_module_config_path(ARQUIVO);
	std::string s = p ? p : "";
	bfree(p);
	return s;
}

void carregar()
{
	if (carregado) {
		return;
	}
	carregado = true;
	obs_data_t *dados = obs_data_create_from_json_file_safe(caminho().c_str(), "bak");
	if (!dados) {
		return;
	}
	obs_data_array_t *lista = obs_data_get_array(dados, "placas");
	size_t n = lista ? obs_data_array_count(lista) : 0;
	std::lock_guard<std::mutex> lock(placasMutex);
	for (size_t i = 0; i < n; i++) {
		obs_data_t *pd = obs_data_array_item(lista, i);
		Placa p;
		p.driver = obs_data_get_string(pd, "driver");
		obs_data_array_t *es = obs_data_get_array(pd, "entradas");
		for (size_t j = 0; es && j < obs_data_array_count(es); j++) {
			obs_data_t *ed = obs_data_array_item(es, j);
			p.entradas.push_back(obs_data_get_string(ed, "nome"));
			obs_data_release(ed);
		}
		obs_data_array_release(es);
		obs_data_array_t *cs = obs_data_get_array(pd, "canais");
		size_t m = cs ? obs_data_array_count(cs) : 0;
		for (size_t j = 0; j < m; j++) {
			obs_data_t *cd = obs_data_array_item(cs, j);
			obs_data_t *fonteDados = obs_data_get_obj(cd, "fonte");
			CanalDaPlaca c;
			c.entrada = (int)obs_data_get_int(cd, "entrada");
			obs_data_set_default_int(cd, "entrada2", -1);
			c.entrada2 = (int)obs_data_get_int(cd, "entrada2");
			c.fonte = fonteDados ? obs_load_private_source(fonteDados) : nullptr;
			if (c.fonte) {
				pendurar(c);
				p.canais.push_back(c);
			}
			obs_data_release(fonteDados);
			obs_data_release(cd);
		}
		obs_data_array_release(cs);
		obs_data_release(pd);
		/* 09/12: a placa fica mesmo sem canais (ela entra vazia e marca depois) */
		if (!p.driver.empty()) {
			placas.push_back(p);
		}
	}
	obs_data_array_release(lista);
	obs_data_array_t *progs = obs_data_get_array(dados, "programas");
	for (size_t i = 0; progs && i < obs_data_array_count(progs); i++) {
		obs_data_t *pd = obs_data_array_item(progs, i);
		obs_data_t *fonteDados = obs_data_get_obj(pd, "fonte");
		Programa pr;
		pr.fonte = fonteDados ? obs_load_private_source(fonteDados) : nullptr;
		if (pr.fonte) {
			pendurar(pr);
			programas.push_back(pr);
		}
		obs_data_release(fonteDados);
		obs_data_release(pd);
	}
	obs_data_array_release(progs);
	obs_data_release(dados);
}

void eventoDoFrontend(enum obs_frontend_event evento, void *)
{
	if (evento == OBS_FRONTEND_EVENT_FINISHED_LOADING) {
		carregar();
	} else if (evento == OBS_FRONTEND_EVENT_EXIT) {
		pl_som_salvar();
		std::lock_guard<std::mutex> lock(placasMutex);
		for (Placa &p : placas) {
			soltar(p);
		}
		placas.clear();
		for (Programa &pr : programas) {
			CanalDaPlaca c;
			c.fonte = pr.fonte;
			c.saida = pr.saida;
			soltarCanal(c);
		}
		programas.clear();
	}
}

} // namespace

bool pl_som_canal_global(int canal)
{
	return (canal >= 1 && canal <= 6) || (canal >= PL_SOM_PRIMEIRO_CANAL && canal <= PL_SOM_ULTIMO_CANAL);
}

void pl_som_load(void)
{
	obs_frontend_add_event_callback(eventoDoFrontend, nullptr);
}

void pl_som_unload(void)
{
	obs_frontend_remove_event_callback(eventoDoFrontend, nullptr);
}

void pl_som_salvar(void)
{
	if (!carregado) {
		return;
	}
	obs_data_t *dados = obs_data_create();
	obs_data_array_t *lista = obs_data_array_create();
	{
		std::lock_guard<std::mutex> lock(placasMutex);
		for (Placa &p : placas) {
			obs_data_t *pd = obs_data_create();
			obs_data_set_string(pd, "driver", p.driver.c_str());
			obs_data_array_t *cs = obs_data_array_create();
			for (CanalDaPlaca &c : p.canais) {
				obs_data_t *cd = obs_data_create();
				obs_data_set_int(cd, "entrada", c.entrada);
				obs_data_set_int(cd, "entrada2", c.entrada2);
				/* tudo da fonte: nome, ajustes, volume, mudo, fone e efeitos */
				obs_data_t *fonteDados = obs_save_source(c.fonte);
				obs_data_set_obj(cd, "fonte", fonteDados);
				obs_data_release(fonteDados);
				obs_data_array_push_back(cs, cd);
				obs_data_release(cd);
			}
			obs_data_set_array(pd, "canais", cs);
			obs_data_array_release(cs);
			obs_data_array_t *es = obs_data_array_create();
			for (const std::string &e : p.entradas) {
				obs_data_t *ed = obs_data_create();
				obs_data_set_string(ed, "nome", e.c_str());
				obs_data_array_push_back(es, ed);
				obs_data_release(ed);
			}
			obs_data_set_array(pd, "entradas", es);
			obs_data_array_release(es);
			obs_data_array_push_back(lista, pd);
			obs_data_release(pd);
		}
	}
	obs_data_set_array(dados, "placas", lista);
	obs_data_array_release(lista);
	obs_data_array_t *progs = obs_data_array_create();
	{
		std::lock_guard<std::mutex> lock(placasMutex);
		for (Programa &pr : programas) {
			obs_data_t *pd = obs_data_create();
			obs_data_t *fonteDados = obs_save_source(pr.fonte);
			obs_data_set_obj(pd, "fonte", fonteDados);
			obs_data_release(fonteDados);
			obs_data_array_push_back(progs, pd);
			obs_data_release(pd);
		}
	}
	obs_data_set_array(dados, "programas", progs);
	obs_data_array_release(progs);
	obs_data_save_json_safe(dados, caminho().c_str(), "tmp", "bak");
	obs_data_release(dados);
}

/* 03/12: a lista vem direto do Windows (HKLM\SOFTWARE\ASIO), do mesmo jeito que o win-asio monta a
 * dele (nome = "Description" ou o nome da chave). Pedir a lista pelo tipo da fonte
 * (obs_get_source_properties) derrubava o programa: o aviso de troca de placa do win-asio usa a fonte, que
 * não existe nesse caso. */
static std::vector<std::string> placasDoWindows()
{
	static const char *ignorar[] = {"ASIO DirectX Full Duplex", "ASIO Multimedia Driver", "Realtek ASIO"};
	std::vector<std::string> nomes;
#ifndef _WIN32
	/* Mac (beta 16/12): placa ASIO é só do Windows; no Mac a lista fica vazia por enquanto */
	(void)ignorar;
	return nomes;
#else
	HKEY raiz = nullptr;
	if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SOFTWARE\\ASIO", 0, KEY_READ, &raiz) != ERROR_SUCCESS) {
		return nomes;
	}
	for (DWORD i = 0;; i++) {
		char chave[256];
		DWORD tam = sizeof(chave);
		if (RegEnumKeyExA(raiz, i, chave, &tam, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) {
			break;
		}
		std::string nome = chave;
		wchar_t desc[256];
		DWORD bytes = sizeof(desc);
		if (RegGetValueW(raiz, std::wstring(chave, chave + strlen(chave)).c_str(), L"Description",
				 RRF_RT_REG_SZ, nullptr, desc, &bytes) == ERROR_SUCCESS) {
			char utf8[512];
			if (WideCharToMultiByte(CP_UTF8, 0, desc, -1, utf8, sizeof(utf8), nullptr, nullptr) > 0) {
				nome = utf8;
			}
		}
		bool fora = false;
		for (const char *x : ignorar) {
			fora = fora || nome == x;
		}
		if (!fora) {
			nomes.push_back(nome);
		}
	}
	RegCloseKey(raiz);
	return nomes;
#endif
}

size_t pl_som_placas_total(void)
{
	return placasDoWindows().size();
}

bool pl_som_placa_nome(size_t i, char *nome, size_t tam)
{
	std::vector<std::string> nomes = placasDoWindows();
	if (i >= nomes.size()) {
		return false;
	}
	snprintf(nome, tam, "%s", nomes[i].c_str());
	return true;
}

/* 09/12, pedido 08 etapa 2 (decisão dela): a placa entra SEM canais; ela marca os que usa depois */
int pl_som_placa_ligar(const char *driver)
{
	if (!driver || !*driver) {
		return 0;
	}
	{
		std::lock_guard<std::mutex> lock(placasMutex);
		for (Placa &p : placas) {
			if (p.driver == driver) {
				return (int)p.entradas.size();
			}
		}
	}
	carregado = true;
	std::vector<std::string> entradas = perguntarEntradas(driver);
	if (entradas.empty()) {
		/* 03/12: o driver não abriu (instalado com o live aberto, placa fora do cabo ou presa em outro
		 * programa) — melhor avisar do que criar uma placa muda */
		blog(LOG_WARNING, "[somun som] a placa %s não abriu (nenhuma entrada)", driver);
		return 0;
	}
	Placa p;
	p.driver = driver;
	p.entradas = entradas;
	{
		std::lock_guard<std::mutex> lock(placasMutex);
		placas.push_back(p);
	}
	pl_som_salvar();
	blog(LOG_INFO, "[somun som] placa adicionada sem canais: %s (%d entradas)", driver, (int)entradas.size());
	return (int)entradas.size();
}

std::vector<std::string> pl_som_placa_entradas(const char *driver)
{
	{
		std::lock_guard<std::mutex> lock(placasMutex);
		for (Placa &p : placas) {
			if (p.driver == (driver ? driver : "") && !p.entradas.empty()) {
				return p.entradas;
			}
		}
	}
	/* placa de uma versão antiga (sem a lista guardada): pergunta ao driver e guarda */
	std::vector<std::string> nomes = driver && *driver ? perguntarEntradas(driver) : std::vector<std::string>();
	if (!nomes.empty()) {
		std::lock_guard<std::mutex> lock(placasMutex);
		for (Placa &p : placas) {
			if (p.driver == driver) {
				p.entradas = nomes;
			}
		}
	}
	return nomes;
}

std::vector<PlSomCanal> pl_som_placa_canais(const char *driver)
{
	std::vector<PlSomCanal> lista;
	std::lock_guard<std::mutex> lock(placasMutex);
	for (Placa &p : placas) {
		if (p.driver != (driver ? driver : "")) {
			continue;
		}
		for (CanalDaPlaca &c : p.canais) {
			lista.push_back({c.entrada, c.entrada2, obs_source_get_name(c.fonte)});
		}
	}
	return lista;
}

void pl_som_placa_canais_set(const char *driver, const std::vector<PlSomCanal> &quer)
{
	std::string nomeDriver = driver ? driver : "";
	std::vector<CanalDaPlaca> velhos;
	{
		std::lock_guard<std::mutex> lock(placasMutex);
		bool achou = false;
		for (Placa &p : placas) {
			if (p.driver == nomeDriver) {
				velhos = p.canais;
				achou = true;
			}
		}
		if (!achou) {
			return;
		}
	}
	/* fora da trava: criar fonte, pendurar e renomear avisam outras partes, que podem perguntar a origem */
	std::vector<CanalDaPlaca> novos;
	for (const PlSomCanal &q : quer) {
		CanalDaPlaca c;
		auto it = std::find_if(velhos.begin(), velhos.end(), [&](const CanalDaPlaca &v) {
			return v.entrada == q.entrada && v.entrada2 == q.entrada2;
		});
		if (it != velhos.end()) {
			/* o canal já existia: fica com tudo (volume, efeitos, grupo) */
			c = *it;
			velhos.erase(it);
		} else {
			c.entrada = q.entrada;
			c.entrada2 = q.entrada2;
			obs_data_t *se = ajustesDaEntrada(nomeDriver.c_str(), q.entrada, q.entrada2);
			std::string nome = q.nome.empty() ? nomeDoCanal(nomeDriver.c_str(), q.entrada, q.entrada2)
							  : q.nome;
			c.fonte = obs_source_create_private(ASIO_ID, nome.c_str(), se);
			obs_data_release(se);
			if (!c.fonte) {
				continue;
			}
		}
		if (!q.nome.empty() && q.nome != obs_source_get_name(c.fonte)) {
			obs_source_set_name(c.fonte, q.nome.c_str());
		}
		novos.push_back(c);
	}
	/* os que saíram soltam o canal de saída antes dos novos pegarem um */
	for (CanalDaPlaca &c : velhos) {
		soltarCanal(c);
	}
	for (CanalDaPlaca &c : novos) {
		if (c.saida <= 0) {
			pendurar(c);
		}
	}
	{
		std::lock_guard<std::mutex> lock(placasMutex);
		for (Placa &p : placas) {
			if (p.driver == nomeDriver) {
				p.canais = novos;
			}
		}
	}
	pl_som_salvar();
}

void pl_som_placa_tirar(const char *driver)
{
	{
		std::lock_guard<std::mutex> lock(placasMutex);
		for (size_t i = 0; i < placas.size(); i++) {
			if (placas[i].driver == (driver ? driver : "")) {
				soltar(placas[i]);
				placas.erase(placas.begin() + (long)i);
				break;
			}
		}
	}
	pl_som_salvar();
}

/* 04/12: tira um canal só (da placa ou do computador); a placa some quando fica sem canais */
bool pl_som_canal_tirar(struct obs_source *fonte)
{
	if (!fonte) {
		return false;
	}
	for (int ch = 1; ch <= 6; ch++) {
		obs_source_t *g = obs_get_output_source(ch);
		bool igual = g == fonte;
		obs_source_release(g);
		if (igual) {
			obs_set_output_source(ch, nullptr);
			obs_frontend_save();
			return true;
		}
	}
	bool achou = false;
	{
		std::lock_guard<std::mutex> lock(placasMutex);
		for (size_t i = 0; i < programas.size() && !achou; i++) {
			if (programas[i].fonte == fonte) {
				CanalDaPlaca c;
				c.fonte = programas[i].fonte;
				c.saida = programas[i].saida;
				soltarCanal(c);
				programas.erase(programas.begin() + (long)i);
				achou = true;
			}
		}
		for (size_t i = 0; i < placas.size() && !achou; i++) {
			Placa &p = placas[i];
			for (size_t j = 0; j < p.canais.size(); j++) {
				CanalDaPlaca &c = p.canais[j];
				if (c.fonte != fonte) {
					continue;
				}
				if (c.saida > 0) {
					obs_source_t *atual = obs_get_output_source(c.saida);
					if (atual == c.fonte) {
						obs_set_output_source(c.saida, nullptr);
					}
					obs_source_release(atual);
				}
				obs_source_release(c.fonte);
				p.canais.erase(p.canais.begin() + (long)j);
				/* 09/12: a placa continua (sem canais), para marcar de novo */
				achou = true;
				break;
			}
		}
	}
	if (achou) {
		pl_som_salvar();
	}
	return achou;
}

size_t pl_som_placas_ligadas(void)
{
	std::lock_guard<std::mutex> lock(placasMutex);
	return placas.size();
}

bool pl_som_placa_ligada_nome(size_t i, char *driver, size_t tam)
{
	std::lock_guard<std::mutex> lock(placasMutex);
	if (i >= placas.size()) {
		return false;
	}
	snprintf(driver, tam, "%s", placas[i].driver.c_str());
	return true;
}

void pl_som_nome_curto(const char *driver, char *curto, size_t tam)
{
	/* 03/12: tira só palavras inteiras ("ASIO", "Driver", versão "v2"), para "ASIO4ALL v2" virar "ASIO4ALL"
	 * e "UMC ASIO Driver" virar "UMC" */
	std::string s = driver ? driver : "";
	for (char &ch : s) {
		if (ch == '(' || ch == ')') {
			ch = ' ';
		}
	}
	s += ' ';
	std::string limpo;
	std::string palavra;
	for (char ch : s) {
		if (ch != ' ') {
			palavra.push_back(ch);
			continue;
		}
		if (palavra.empty()) {
			continue;
		}
		std::string m;
		for (char c : palavra) {
			m.push_back((char)tolower((unsigned char)c));
		}
		bool versao = m.size() >= 2 && m[0] == 'v' && isdigit((unsigned char)m[1]);
		if (m != "asio" && m != "driver" && !versao) {
			if (!limpo.empty()) {
				limpo.push_back(' ');
			}
			limpo += palavra;
		}
		palavra.clear();
	}
	snprintf(curto, tam, "%s", limpo.empty() ? (driver ? driver : "") : limpo.c_str());
}

void pl_som_origem(struct obs_source *fonte, char *texto, size_t tam)
{
	snprintf(texto, tam, "%s", "");
	if (!fonte) {
		return;
	}
	{
		std::lock_guard<std::mutex> lock(placasMutex);
		for (Placa &p : placas) {
			for (CanalDaPlaca &c : p.canais) {
				if (c.fonte == fonte) {
					char curto[128];
					pl_som_nome_curto(p.driver.c_str(), curto, sizeof(curto));
					snprintf(texto, tam, "%s · %s", curto,
						 numeroDoCanal(c.entrada, c.entrada2).c_str());
					return;
				}
			}
		}
	}
	for (int ch = 1; ch <= 6; ch++) {
		obs_source_t *g = obs_get_output_source(ch);
		bool igual = g == fonte;
		obs_source_release(g);
		if (igual) {
			const char *chave = ch <= 2 ? "Som.FromComputer" : "Som.FromMic";
			if (ch > 2 && pl_som_tipo(fonte) == std::string("estereo")) {
				chave = "Som.FromStereo";
			}
			snprintf(texto, tam, "%s", obs_module_text(chave));
			return;
		}
	}
	const char *id = obs_source_get_unversioned_id(fonte);
	if (id && strcmp(id, PROGRAMA_ID) == 0) {
		snprintf(texto, tam, "%s", obs_module_text("Som.FromProgram"));
		return;
	}
	if (id && strcmp(id, PL_PHONE_SOURCE_ID) == 0) {
		snprintf(texto, tam, "%s", obs_module_text("Som.FromPhone"));
	} else if (id && strncmp(id, "projeto_live_mirror", 19) == 0) {
		snprintf(texto, tam, "%s", obs_module_text("Som.FromProjection"));
	} else if (id && strcmp(id, ASIO_ID) == 0) {
		snprintf(texto, tam, "%s", obs_module_text("Som.FromCard"));
	} else {
		snprintf(texto, tam, "%s", obs_module_text("Som.FromEntry"));
	}
}

int pl_som_taxa(void)
{
	struct obs_audio_info info = {};
	return obs_get_audio_info(&info) ? (int)info.samples_per_sec : 0;
}

/* ---- 09/12, pedido 08 etapa 2: o tipo do canal e o som de um programa ---- */

void pl_som_tipo_set(struct obs_source *fonte, const char *tipo)
{
	obs_data_t *priv = fonte ? obs_source_get_private_settings(fonte) : nullptr;
	if (priv) {
		obs_data_set_string(priv, "somun_tipo", tipo ? tipo : "");
		obs_data_release(priv);
	}
}

std::string pl_som_tipo(struct obs_source *fonte)
{
	obs_data_t *priv = fonte ? obs_source_get_private_settings(fonte) : nullptr;
	std::string t = priv ? obs_data_get_string(priv, "somun_tipo") : "";
	obs_data_release(priv);
	return t;
}

std::vector<std::pair<std::string, std::string>> pl_som_programas_abertos(void)
{
	std::vector<std::pair<std::string, std::string>> lista;
	obs_properties_t *props = obs_get_source_properties(PROGRAMA_ID);
	obs_property_t *p = props ? obs_properties_get(props, "window") : nullptr;
	size_t n = p ? obs_property_list_item_count(p) : 0;
	for (size_t i = 0; i < n; i++) {
		const char *valor = obs_property_list_item_string(p, i);
		const char *nome = obs_property_list_item_name(p, i);
		if (valor && *valor) {
			lista.emplace_back(nome ? nome : valor, valor);
		}
	}
	obs_properties_destroy(props);
	return lista;
}

bool pl_som_programa_adicionar(const char *janela, const char *nome)
{
	if (!janela || !*janela) {
		return false;
	}
	carregado = true;
	obs_data_t *s = obs_data_create();
	obs_data_set_string(s, "window", janela);
	/* acha o programa pelo executável, mesmo que o título da janela mude (música trocando no Spotify) */
	obs_data_set_int(s, "priority", 2);
	Programa pr;
	pr.fonte = obs_source_create_private(PROGRAMA_ID, nome && *nome ? nome : "Programa", s);
	obs_data_release(s);
	if (!pr.fonte) {
		return false;
	}
	pendurar(pr);
	{
		std::lock_guard<std::mutex> lock(placasMutex);
		programas.push_back(pr);
	}
	pl_som_salvar();
	return true;
}

std::vector<std::string> pl_som_programas_nomes(void)
{
	std::vector<std::string> nomes;
	std::lock_guard<std::mutex> lock(placasMutex);
	for (Programa &pr : programas) {
		nomes.push_back(obs_source_get_name(pr.fonte));
	}
	return nomes;
}

void pl_som_programa_remover(size_t i)
{
	obs_source_t *fonte = nullptr;
	{
		std::lock_guard<std::mutex> lock(placasMutex);
		if (i < programas.size()) {
			fonte = obs_source_get_ref(programas[i].fonte);
		}
	}
	if (fonte) {
		pl_som_canal_tirar(fonte);
		obs_source_release(fonte);
	}
}

/* ---- 09/12, pedido 08 etapa 3: a cor do canal ---- */

std::string pl_som_cor(struct obs_source *fonte)
{
	if (!fonte) {
		return "programa";
	}
	obs_data_t *priv = obs_source_get_private_settings(fonte);
	std::string escolhida = priv ? obs_data_get_string(priv, "somun_cor") : "";
	obs_data_release(priv);
	if (!escolhida.empty()) {
		return escolhida;
	}
	std::string tipo = pl_som_tipo(fonte);
	if (tipo == "microfone") {
		return "vozes";
	}
	if (tipo == "estereo") {
		return "instrumentos";
	}
	if (tipo == "computador" || tipo == "programa") {
		return "programa";
	}
	const char *id = obs_source_get_unversioned_id(fonte);
	if (id && strcmp(id, PL_PHONE_SOURCE_ID) == 0) {
		return "vozes";
	}
	if (id && (strcmp(id, ASIO_ID) == 0 || strcmp(id, "wasapi_input_capture") == 0)) {
		/* canal da placa: pelo nome que ela deu */
		std::string n;
		for (const char *c = obs_source_get_name(fonte); c && *c; c++) {
			n.push_back((char)tolower((unsigned char)*c));
		}
		static const char *vozes[] = {"voz",   "vocal", "pastor",  "pregador", "prega",
					      "mic",   "back",  "ministr", "cantor",   "lider",
					      "líder", "fala",  "palavra", "apresent"};
		for (const char *v : vozes) {
			if (n.find(v) != std::string::npos) {
				return "vozes";
			}
		}
		return id && strcmp(id, "wasapi_input_capture") == 0 ? "vozes" : "instrumentos";
	}
	return "programa";
}

bool pl_som_cor_escolhida(struct obs_source *fonte)
{
	obs_data_t *priv = fonte ? obs_source_get_private_settings(fonte) : nullptr;
	bool sim = priv && *obs_data_get_string(priv, "somun_cor");
	obs_data_release(priv);
	return sim;
}

void pl_som_cor_set(struct obs_source *fonte, const char *cor)
{
	obs_data_t *priv = fonte ? obs_source_get_private_settings(fonte) : nullptr;
	if (priv) {
		obs_data_set_string(priv, "somun_cor", cor ? cor : "");
		obs_data_release(priv);
	}
	pl_som_salvar();
	obs_frontend_save();
}

const char *pl_som_cor_hex(const std::string &cor)
{
	if (cor == "vozes") {
		return SOMUN_COR_VOZES;
	}
	if (cor == "instrumentos") {
		return SOMUN_COR_INSTRUMENTOS;
	}
	return SOMUN_COR_PROGRAMA;
}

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

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <util/platform.h>

#include <windows.h>

#include <cctype>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace {

#define ARQUIVO "somun-som.json"
#define ASIO_ID "asio_input_capture"

struct CanalDaPlaca {
	obs_source_t *fonte = nullptr;
	int entrada = 0;
	int saida = 0; /* canal de saída do OBS (32..63) */
};

struct Placa {
	std::string driver;
	std::vector<CanalDaPlaca> canais;
};

std::mutex placasMutex;
std::vector<Placa> placas;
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

obs_data_t *ajustesDaEntrada(const char *driver, int entrada)
{
	obs_data_t *s = obs_data_create();
	obs_data_set_string(s, "device_name", driver);
	/* a mesma entrada nos dois lados (o canal fica no meio, como uma mesa) */
	obs_data_set_int(s, "OBS.Channels.0", entrada);
	obs_data_set_int(s, "OBS.Channels.1", entrada);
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

std::string nomeDoCanal(const char *driver, int entrada)
{
	char curto[128];
	pl_som_nome_curto(driver, curto, sizeof(curto));
	return std::string(curto) + " · " + std::to_string(entrada + 1);
}

void soltar(Placa &p)
{
	for (CanalDaPlaca &c : p.canais) {
		if (c.saida > 0) {
			obs_source_t *atual = obs_get_output_source(c.saida);
			if (atual == c.fonte) {
				obs_set_output_source(c.saida, nullptr);
			}
			obs_source_release(atual);
		}
		obs_source_release(c.fonte);
	}
	p.canais.clear();
}

void pendurar(CanalDaPlaca &c)
{
	c.saida = canalLivre();
	if (c.saida > 0) {
		obs_set_output_source(c.saida, c.fonte);
	} else {
		blog(LOG_WARNING, "[somun som] sem canal de saída livre para %s", obs_source_get_name(c.fonte));
	}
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
		obs_data_array_t *cs = obs_data_get_array(pd, "canais");
		size_t m = cs ? obs_data_array_count(cs) : 0;
		for (size_t j = 0; j < m; j++) {
			obs_data_t *cd = obs_data_array_item(cs, j);
			obs_data_t *fonteDados = obs_data_get_obj(cd, "fonte");
			CanalDaPlaca c;
			c.entrada = (int)obs_data_get_int(cd, "entrada");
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
		if (!p.canais.empty()) {
			placas.push_back(p);
		}
	}
	obs_data_array_release(lista);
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
				/* tudo da fonte: nome, ajustes, volume, mudo, fone e efeitos */
				obs_data_t *fonteDados = obs_save_source(c.fonte);
				obs_data_set_obj(cd, "fonte", fonteDados);
				obs_data_release(fonteDados);
				obs_data_array_push_back(cs, cd);
				obs_data_release(cd);
			}
			obs_data_set_array(pd, "canais", cs);
			obs_data_array_release(cs);
			obs_data_array_push_back(lista, pd);
			obs_data_release(pd);
		}
	}
	obs_data_set_array(dados, "placas", lista);
	obs_data_array_release(lista);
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

int pl_som_placa_ligar(const char *driver)
{
	if (!driver || !*driver) {
		return 0;
	}
	{
		std::lock_guard<std::mutex> lock(placasMutex);
		for (Placa &p : placas) {
			if (p.driver == driver) {
				return (int)p.canais.size();
			}
		}
	}
	carregado = true;

	/* a primeira entrada diz quantas a placa tem */
	obs_data_t *s = ajustesDaEntrada(driver, 0);
	std::string nome = nomeDoCanal(driver, 0);
	obs_source_t *primeira = obs_source_create_private(ASIO_ID, nome.c_str(), s);
	obs_data_release(s);
	if (!primeira) {
		return 0;
	}
	std::vector<std::string> entradas = entradasDa(primeira);
	if (entradas.empty()) {
		/* 03/12: o driver não abriu (instalado com o live aberto, placa fora do cabo ou presa em outro
		 * programa) — melhor avisar do que criar um canal mudo */
		blog(LOG_WARNING, "[somun som] a placa %s não abriu (nenhuma entrada)", driver);
		obs_source_release(primeira);
		return 0;
	}
	size_t total = entradas.size();

	Placa p;
	p.driver = driver;
	for (size_t e = 0; e < total; e++) {
		CanalDaPlaca c;
		c.entrada = (int)e;
		if (e == 0) {
			c.fonte = primeira;
		} else {
			obs_data_t *se = ajustesDaEntrada(driver, (int)e);
			c.fonte = obs_source_create_private(ASIO_ID, nomeDoCanal(driver, (int)e).c_str(), se);
			obs_data_release(se);
		}
		if (c.fonte) {
			pendurar(c);
			p.canais.push_back(c);
		}
	}
	int criados = (int)p.canais.size();
	{
		std::lock_guard<std::mutex> lock(placasMutex);
		placas.push_back(p);
	}
	pl_som_salvar();
	blog(LOG_INFO, "[somun som] placa ligada: %s (%d entradas)", driver, criados);
	return criados;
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
				if (p.canais.empty()) {
					placas.erase(placas.begin() + (long)i);
				}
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
					snprintf(texto, tam, "%s · %d", curto, c.entrada + 1);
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
			snprintf(texto, tam, "%s", obs_module_text(ch <= 2 ? "Som.FromComputer" : "Som.FromMic"));
			return;
		}
	}
	const char *id = obs_source_get_unversioned_id(fonte);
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

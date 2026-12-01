#pragma once

#include <curl/curl.h>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using Conteo = std::map<std::string, int>;

inline std::vector<std::string> leer_urls(const std::string& archivo) {
    std::ifstream f(archivo);
    if (!f) throw std::runtime_error("No se pudo abrir el archivo de URLs: " + archivo);

    std::vector<std::string> urls;
    std::string linea;
    while (std::getline(f, linea)) {
        size_t ini = linea.find_first_not_of(" \t\r");
        size_t fin = linea.find_last_not_of(" \t\r");
        if (ini == std::string::npos) continue;
        linea = linea.substr(ini, fin - ini + 1);

        if (linea[0] == '#') continue;
        urls.push_back(linea);
    }
    return urls;
}

inline std::string nombre_libro(const std::string& url) {
    std::string nombre = url.substr(url.find_last_of('/') + 1);
    size_t punto = nombre.find_last_of('.');
    if (punto != std::string::npos) nombre = nombre.substr(0, punto);

    for (char& c : nombre)
        if (c == '-' || c == ',' || c == ' ') c = '_';
    return nombre.empty() ? "libro" : nombre;
}

static size_t escribir_datos(void* contenido, size_t tam, size_t n, void* destino) {
    std::string* texto = static_cast<std::string*>(destino);
    texto->append(static_cast<char*>(contenido), tam * n);
    return tam * n;
}

inline std::string descargar_libro(const std::string& url) {

    if (url.find("://") == std::string::npos) {
        std::ifstream f(url, std::ios::binary);
        if (!f) throw std::runtime_error("No se pudo abrir el archivo local " + url);
        std::ostringstream contenido;
        contenido << f.rdbuf();
        return contenido.str();
    }

    CURL* curl = curl_easy_init();
    if (!curl) throw std::runtime_error("No se pudo iniciar libcurl");

    std::string texto;

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, escribir_datos);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &texto);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 60L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT,
        "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) bolsa-palabras-mpi");

    CURLcode res = curl_easy_perform(curl);

    long codigo_http = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &codigo_http);
    curl_easy_cleanup(curl);

    if (res != CURLE_OK)
        throw std::runtime_error("Error al descargar " + url + ": " + curl_easy_strerror(res));

    bool es_file = url.rfind("file://", 0) == 0;
    if (!es_file && codigo_http != 200)
        throw std::runtime_error("El servidor respondió " + std::to_string(codigo_http) +
                                 " para " + url);
    return texto;
}

inline std::string quitar_encabezado_gutenberg(const std::string& texto) {
    size_t inicio = texto.find("*** START OF");
    size_t fin    = texto.find("*** END OF");

    if (inicio == std::string::npos) {
        inicio = 0;
    } else {
        inicio = texto.find('\n', inicio);
        if (inicio == std::string::npos) inicio = 0;
    }
    if (fin == std::string::npos || fin < inicio)
        fin = texto.size();

    return texto.substr(inicio, fin - inicio);
}

inline Conteo contar_palabras(const std::string& texto) {
    Conteo conteo;
    std::string palabra;

    for (char c : texto) {
        unsigned char uc = static_cast<unsigned char>(c);

        if (std::isalpha(uc)) {
            palabra += static_cast<char>(std::tolower(uc));
        } else if (!palabra.empty()) {
            conteo[palabra]++;
            palabra.clear();
        }
    }
    if (!palabra.empty()) conteo[palabra]++;
    return conteo;
}

inline Conteo procesar_libro(const std::string& url, int rank) {
    try {
        std::string texto  = descargar_libro(url);
        std::string limpio = quitar_encabezado_gutenberg(texto);
        return contar_palabras(limpio);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "[proceso %d] AVISO: %s (el libro queda vacío)\n", rank, e.what());
        return Conteo();
    }
}

inline std::string construir_csv(const std::vector<std::string>& nombres,
                                 const std::vector<Conteo>& conteos) {
    std::set<std::string> vocabulario;
    for (const Conteo& c : conteos)
        for (const auto& par : c)
            vocabulario.insert(par.first);

    std::ostringstream csv;

    csv << "libro";
    for (const std::string& palabra : vocabulario) csv << ',' << palabra;
    csv << '\n';

    for (size_t i = 0; i < conteos.size(); ++i) {
        csv << nombres[i];
        for (const std::string& palabra : vocabulario) {
            auto it = conteos[i].find(palabra);
            csv << ',' << (it == conteos[i].end() ? 0 : it->second);
        }
        csv << '\n';
    }
    return csv.str();
}

inline void guardar_archivo(const std::string& ruta, const std::string& contenido) {
    std::ofstream f(ruta);
    if (!f) throw std::runtime_error("No se pudo escribir " + ruta);
    f << contenido;
}

inline void serializar(std::ostringstream& salida, int indice, const Conteo& conteo) {
    salida << '#' << indice << '\n';
    for (const auto& par : conteo)
        salida << par.first << ' ' << par.second << '\n';
}

inline void deserializar(const std::string& datos, std::vector<Conteo>& conteos) {
    std::istringstream entrada(datos);
    std::string linea;
    int actual = -1;
    while (std::getline(entrada, linea)) {
        if (linea.empty()) continue;
        if (linea[0] == '#') {
            actual = std::stoi(linea.substr(1));
            continue;
        }
        size_t esp = linea.find(' ');
        conteos[actual][linea.substr(0, esp)] = std::stoi(linea.substr(esp + 1));
    }
}

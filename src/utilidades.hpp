// ============================================================================
// utilidades.hpp
// ----------------------------------------------------------------------------
// Funciones que usan TANTO la versión serial COMO la paralela.
// Las juntamos aquí para no repetir código: así garantizamos que ambas
// versiones hacen exactamente el mismo trabajo y la comparación es justa.
//
// Contenido:
//   1. leer_urls()                  -> lee la lista de libros desde un archivo
//   2. nombre_libro()               -> saca un nombre corto para cada libro
//   3. descargar_libro()            -> obtiene el texto (internet o disco)
//   4. quitar_encabezado_gutenberg()-> quita la licencia de Gutenberg
//   5. contar_palabras()            -> arma el diccionario palabra -> conteo
//   6. procesar_libro()             -> 3 + 4 + 5 juntos
//   7. construir_csv()              -> arma la matriz de Bolsa de Palabras
//   8. serializar()/deserializar()  -> convierte conteos a texto para MPI
// ============================================================================
#pragma once   // evita que este archivo se incluya dos veces al compilar

#include <curl/curl.h>   // libcurl: biblioteca para descargar desde internet
#include <cctype>        // isalpha(), tolower()
#include <cstdio>        // fprintf()
#include <fstream>       // leer y escribir archivos
#include <map>           // std::map: diccionario ordenado
#include <set>           // std::set: conjunto sin repetidos
#include <sstream>       // ostringstream / istringstream: armar y leer texto
#include <stdexcept>     // runtime_error: para reportar errores
#include <string>
#include <vector>

// "Conteo" es el diccionario de UN libro:  palabra -> cuántas veces aparece.
// Ej: {"be": 3, "not": 2, "to": 3}
// Usamos std::map porque mantiene las palabras en orden alfabético.
using Conteo = std::map<std::string, int>;


// ============================================================================
// 1. LEER LA LISTA DE LIBROS
// ============================================================================
// Recibe el nombre del archivo (ej. "libros.txt") y regresa un vector
// con una URL/ruta por cada línea útil del archivo.
// - Ignora líneas vacías.
// - Ignora líneas que empiezan con '#' (son comentarios).
inline std::vector<std::string> leer_urls(const std::string& archivo) {
    std::ifstream f(archivo);                       // abrir el archivo
    if (!f) throw std::runtime_error("No se pudo abrir el archivo de URLs: " + archivo);

    std::vector<std::string> urls;
    std::string linea;
    while (std::getline(f, linea)) {                // leer línea por línea
        // Quitar espacios, tabs y '\r' al inicio y al final.
        // ('\r' aparece si el archivo se creó en Windows)
        size_t ini = linea.find_first_not_of(" \t\r");
        size_t fin = linea.find_last_not_of(" \t\r");
        if (ini == std::string::npos) continue;     // la línea estaba vacía
        linea = linea.substr(ini, fin - ini + 1);

        if (linea[0] == '#') continue;              // es un comentario
        urls.push_back(linea);                      // es una URL válida
    }
    return urls;
}


// ============================================================================
// 2. NOMBRE CORTO DEL LIBRO
// ============================================================================
// Toma lo que está después de la última '/' y le quita la extensión.
// Ej: "https://.../shakespeare-hamlet.txt" -> "shakespeare_hamlet"
// Este nombre es la etiqueta de cada fila en el CSV.
inline std::string nombre_libro(const std::string& url) {
    std::string nombre = url.substr(url.find_last_of('/') + 1);   // "shakespeare-hamlet.txt"
    size_t punto = nombre.find_last_of('.');
    if (punto != std::string::npos) nombre = nombre.substr(0, punto); // "shakespeare-hamlet"

    // Cambiamos '-', ',' y espacios por '_'.
    // Las comas son importantes: romperían las columnas del CSV.
    for (char& c : nombre)
        if (c == '-' || c == ',' || c == ' ') c = '_';
    return nombre.empty() ? "libro" : nombre;
}


// ============================================================================
// 3. DESCARGAR / LEER UN LIBRO
// ============================================================================

// Función auxiliar que libcurl llama AUTOMÁTICAMENTE cada vez que llega
// un pedazo del archivo que se está descargando (llega en partes, no todo junto).
//   contenido: los bytes que acaban de llegar
//   tam * n:   cuántos bytes son
//   destino:   el string donde vamos juntando el texto (se lo pasamos nosotros)
// Debe regresar cuántos bytes procesó; si regresa otro número, curl aborta.
static size_t escribir_datos(void* contenido, size_t tam, size_t n, void* destino) {
    std::string* texto = static_cast<std::string*>(destino);
    texto->append(static_cast<char*>(contenido), tam * n);   // pegar al final
    return tam * n;
}

// Regresa el texto completo de un libro. Acepta 3 tipos de entrada:
//   - "https://..." o "http://..."  -> lo descarga de internet con libcurl
//   - "file:///ruta/absoluta.txt"   -> libcurl lo lee del disco
//   - "libros/hamlet.txt"           -> ruta normal (sin "://"): se lee del disco
// Si algo falla, lanza una excepción con un mensaje claro.
inline std::string descargar_libro(const std::string& url) {

    // --- Caso A: ruta local (no contiene "://") -> leer el archivo directamente ---
    if (url.find("://") == std::string::npos) {
        std::ifstream f(url, std::ios::binary);
        if (!f) throw std::runtime_error("No se pudo abrir el archivo local " + url);
        std::ostringstream contenido;
        contenido << f.rdbuf();                   // copiar todo el archivo al string
        return contenido.str();
    }

    // --- Caso B: URL -> usar libcurl ---
    CURL* curl = curl_easy_init();                // crear una "sesión" de descarga
    if (!curl) throw std::runtime_error("No se pudo iniciar libcurl");

    std::string texto;                            // aquí se va guardando el libro

    // Configurar la descarga:
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());              // qué descargar
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);            // seguir redirecciones
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, escribir_datos); // quién recibe los datos
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &texto);             // dónde guardarlos
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 60L);                  // máximo 60 s por libro
    // Algunos servidores rechazan programas desconocidos; nos identificamos como navegador.
    curl_easy_setopt(curl, CURLOPT_USERAGENT,
        "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) bolsa-palabras-mpi");

    CURLcode res = curl_easy_perform(curl);       // <-- aquí se hace la descarga

    long codigo_http = 0;                         // 200 = OK, 404 = no existe, 503 = caído...
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &codigo_http);
    curl_easy_cleanup(curl);                      // liberar la sesión

    // Error de conexión (sin internet, servidor no existe, timeout...)
    if (res != CURLE_OK)
        throw std::runtime_error("Error al descargar " + url + ": " + curl_easy_strerror(res));

    // El servidor contestó, pero con error (ej. 503 = mantenimiento).
    // file:// no tiene código HTTP, por eso lo excluimos.
    bool es_file = url.rfind("file://", 0) == 0;
    if (!es_file && codigo_http != 200)
        throw std::runtime_error("El servidor respondió " + std::to_string(codigo_http) +
                                 " para " + url);
    return texto;
}


// ============================================================================
// 4. QUITAR LA LICENCIA DE PROJECT GUTENBERG
// ============================================================================
// Los libros de Gutenberg traen varios párrafos de licencia en inglés al inicio
// y al final. Esas palabras no son del libro y ensuciarían el conteo.
// El libro real está entre las marcas "*** START OF ..." y "*** END OF ...".
// Si el texto no tiene esas marcas (viene de otra fuente), se regresa completo.
inline std::string quitar_encabezado_gutenberg(const std::string& texto) {
    size_t inicio = texto.find("*** START OF");   // npos = no se encontró
    size_t fin    = texto.find("*** END OF");

    if (inicio == std::string::npos) {
        inicio = 0;                               // no hay marca: empezar desde el principio
    } else {
        inicio = texto.find('\n', inicio);        // saltar el resto de la línea de la marca
        if (inicio == std::string::npos) inicio = 0;
    }
    if (fin == std::string::npos || fin < inicio)
        fin = texto.size();                       // no hay marca: llegar hasta el final

    return texto.substr(inicio, fin - inicio);
}


// ============================================================================
// 5. CONTAR PALABRAS
// ============================================================================
// Recorre el texto letra por letra y va armando palabras.
// Reglas:
//   - Una palabra = secuencia de letras (a-z, A-Z).
//   - Números, espacios y signos de puntuación separan palabras.
//   - Todo se pasa a minúsculas: "The" y "the" son la misma palabra.
// Ej: "To be, or not TO be!" -> {be:2, not:1, or:1, to:2}
inline Conteo contar_palabras(const std::string& texto) {
    Conteo conteo;
    std::string palabra;                          // la palabra que vamos armando

    for (char c : texto) {
        // unsigned char evita problemas con caracteres especiales (acentos, etc.)
        unsigned char uc = static_cast<unsigned char>(c);

        if (std::isalpha(uc)) {
            // Es letra: la agregamos (en minúscula) a la palabra actual
            palabra += static_cast<char>(std::tolower(uc));
        } else if (!palabra.empty()) {
            // No es letra y teníamos una palabra armada -> la palabra terminó.
            // conteo[palabra]++ : si la palabra no existía la crea con 0 y le suma 1;
            // si ya existía, solo le suma 1. (Igual que el "Hola Mundo de Diccionarios")
            conteo[palabra]++;
            palabra.clear();                      // empezar una palabra nueva
        }
    }
    if (!palabra.empty()) conteo[palabra]++;      // por si el texto termina en letra
    return conteo;
}


// ============================================================================
// 6. PROCESAR UN LIBRO COMPLETO
// ============================================================================
// Junta los pasos 3, 4 y 5:  descargar -> limpiar -> contar.
// Si la descarga falla, NO detiene el programa: avisa en pantalla y regresa
// un conteo vacío (ese libro saldrá con puros ceros en el CSV).
// "rank" solo se usa para decir qué proceso tuvo el problema.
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


// ============================================================================
// 7. MATRIZ DE BOLSA DE PALABRAS -> CSV
// ============================================================================
// Recibe los nombres de los libros y el conteo de cada uno, y arma el CSV:
//   - Fila 1 (encabezado): "libro" + todas las palabras del vocabulario
//   - Después, una fila por libro con cuántas veces aparece cada palabra
//     (0 si esa palabra no aparece en ese libro)
//
// Ejemplo:
//   libro,art,be,not,romeo,to
//   texto1,0,3,2,0,3
//   texto2,1,0,0,3,0
inline std::string construir_csv(const std::vector<std::string>& nombres,
                                 const std::vector<Conteo>& conteos) {
    // Paso 1: VOCABULARIO = todas las palabras de todos los libros, sin repetir.
    // std::set no admite repetidos y las guarda en orden alfabético.
    std::set<std::string> vocabulario;
    for (const Conteo& c : conteos)
        for (const auto& par : c)                 // par.first = palabra, par.second = conteo
            vocabulario.insert(par.first);

    std::ostringstream csv;                       // aquí vamos escribiendo el CSV

    // Paso 2: ENCABEZADO
    csv << "libro";
    for (const std::string& palabra : vocabulario) csv << ',' << palabra;
    csv << '\n';

    // Paso 3: UNA FILA POR LIBRO
    for (size_t i = 0; i < conteos.size(); ++i) {
        csv << nombres[i];
        for (const std::string& palabra : vocabulario) {
            auto it = conteos[i].find(palabra);   // ¿esta palabra está en este libro?
            csv << ',' << (it == conteos[i].end() ? 0 : it->second);
        }
        csv << '\n';
    }
    return csv.str();
}

// Escribe un string completo en un archivo.
inline void guardar_archivo(const std::string& ruta, const std::string& contenido) {
    std::ofstream f(ruta);
    if (!f) throw std::runtime_error("No se pudo escribir " + ruta);
    f << contenido;
}


// ============================================================================
// 8. SERIALIZACIÓN (para mandar conteos entre procesos con MPI)
// ============================================================================
// MPI solo sabe mandar arreglos de datos simples (bytes, ints...), NO un std::map.
// Por eso convertimos los conteos a TEXTO, lo mandamos como bytes (MPI_CHAR),
// y el proceso que lo recibe lo vuelve a convertir en maps.
//
// Formato del texto:
//   #3            <- empieza el libro con índice 3
//   be 3          <- palabra y conteo
//   not 2
//   #7            <- empieza el libro con índice 7
//   ...

// Agrega el conteo del libro "indice" al texto de salida.
inline void serializar(std::ostringstream& salida, int indice, const Conteo& conteo) {
    salida << '#' << indice << '\n';
    for (const auto& par : conteo)
        salida << par.first << ' ' << par.second << '\n';
}

// Lee el texto recibido y llena conteos[indice] para cada libro que venga en él.
inline void deserializar(const std::string& datos, std::vector<Conteo>& conteos) {
    std::istringstream entrada(datos);
    std::string linea;
    int actual = -1;                              // índice del libro que estamos leyendo
    while (std::getline(entrada, linea)) {
        if (linea.empty()) continue;
        if (linea[0] == '#') {                    // empieza un libro nuevo
            actual = std::stoi(linea.substr(1));
            continue;
        }
        size_t esp = linea.find(' ');             // separar "palabra conteo"
        conteos[actual][linea.substr(0, esp)] = std::stoi(linea.substr(esp + 1));
    }
}

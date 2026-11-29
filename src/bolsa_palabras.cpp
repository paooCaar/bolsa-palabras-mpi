// ============================================================================
// bolsa_palabras.cpp
// ----------------------------------------------------------------------------
// Proyecto Clausura - Cómputo Paralelo y en la Nube
// Bolsa de Palabras con MPI para el análisis de texto.
//
// QUÉ HACE:
//   Recibe una lista de k libros, cuenta cuántas veces aparece cada palabra
//   en cada libro y genera la matriz de Bolsa de Palabras en CSV.
//   Lo hace de dos formas (serial y paralela con MPI), mide el tiempo de
//   cada una e imprime el speed-up = tiempo_serial / tiempo_paralelo.
//
// ENTRADA:
//   - Número de procesos q  -> se indica con  mpirun -np q
//   - Archivo con la lista de libros (una URL o ruta por línea)
//
// SALIDA:
//   - bolsa_palabras.csv          -> matriz generada por la versión paralela
//   - bolsa_palabras_serial.csv   -> matriz generada por la versión serial
//   - En pantalla: tiempos, speed-up y si ambas matrices son iguales
//
// USO:
//   mpirun -np 4 ./bin/bolsa_palabras libros.txt           (desde internet)
//   mpirun -np 4 ./bin/bolsa_palabras libros_locales.txt   (desde la carpeta libros/)
//
// CONCEPTOS MPI:
//   - Todos los procesos ejecutan ESTE MISMO programa al mismo tiempo.
//   - Cada proceso tiene un número "rank" (0, 1, ..., q-1) que lo distingue.
//   - Con "if (rank == 0)" hacemos que solo el proceso 0 haga ciertas cosas.
//   - Los procesos NO comparten memoria: para pasarse datos usan funciones
//     de MPI (MPI_Bcast, MPI_Gather, MPI_Gatherv).
// ============================================================================
#include <mpi.h>          // biblioteca MPI
#include <cstdio>         // printf
#include <iostream>
#include "utilidades.hpp" // nuestras funciones compartidas


// ============================================================================
// VERSIÓN SERIAL
// ----------------------------------------------------------------------------
// Un solo proceso hace TODO, un libro tras otro:
//   libro 0 -> libro 1 -> libro 2 -> ... -> libro k-1 -> construir CSV
// Si cada libro tarda t segundos, el total es aproximadamente k * t.
// ============================================================================
std::string version_serial(const std::vector<std::string>& urls,
                           const std::vector<std::string>& nombres) {
    std::vector<Conteo> conteos(urls.size());     // un diccionario por libro
    for (size_t i = 0; i < urls.size(); ++i)
        conteos[i] = procesar_libro(urls[i], 0);  // descargar + limpiar + contar
    return construir_csv(nombres, conteos);
}


// ============================================================================
// VERSIÓN PARALELA (MPI)
// ----------------------------------------------------------------------------
// Idea: repartir los libros entre los q procesos para que trabajen al mismo
// tiempo, y al final juntar los resultados en el proceso 0.
//
//  Paso 1. REPARTO CÍCLICO: el proceso "rank" se queda con los libros i
//          tales que  i % q == rank.
//          Ej. k = 6 libros, q = 4 procesos:
//              P0 -> libros {0, 4}
//              P1 -> libros {1, 5}
//              P2 -> libro  {2}
//              P3 -> libro  {3}
//          Si hay más procesos que libros, los que sobran no hacen nada.
//
//  Paso 2. Cada proceso descarga y cuenta SUS libros (en paralelo con los demás).
//
//  Paso 3. Cada proceso convierte sus conteos a texto (serializar) y se lo
//          manda al proceso 0. Como cada proceso manda una cantidad distinta
//          de bytes, se hace en dos partes:
//            3a. MPI_Gather : el proceso 0 recibe CUÁNTOS bytes manda cada uno
//            3b. MPI_Gatherv: el proceso 0 recibe LOS DATOS de todos
//                (Gatherv = Gather con tamaños Variables)
//
//  Paso 4. El proceso 0 convierte el texto de vuelta a conteos y arma el CSV.
//
// Regresa el CSV en el proceso 0; en los demás procesos regresa "".
// ============================================================================
std::string version_paralela(const std::vector<std::string>& urls,
                             const std::vector<std::string>& nombres,
                             int rank, int num_procesos) {
    const int k = static_cast<int>(urls.size());

    // ---- Pasos 1 y 2: procesar solo los libros que me tocan ----
    // Empiezo en i = rank y avanzo de q en q: rank, rank+q, rank+2q, ...
    std::ostringstream mis_datos;
    for (int i = rank; i < k; i += num_procesos) {
        Conteo conteo = procesar_libro(urls[i], rank);
        serializar(mis_datos, i, conteo);         // agregarlo al texto que voy a mandar
    }
    std::string enviar = mis_datos.str();
    int mi_tam = static_cast<int>(enviar.size()); // cuántos bytes voy a mandar

    // ---- Paso 3a: el proceso 0 recolecta el tamaño de cada proceso ----
    // Después de esto, en el proceso 0: tamanos[p] = bytes que manda el proceso p
    std::vector<int> tamanos(num_procesos), desplazamientos(num_procesos);
    MPI_Gather(&mi_tam, 1, MPI_INT,               // lo que mando: 1 entero
               tamanos.data(), 1, MPI_INT,        // dónde se recibe (solo importa en el 0)
               0, MPI_COMM_WORLD);                // el que recibe es el proceso 0

    // ---- Paso 3b: el proceso 0 recolecta los datos ----
    // El proceso 0 necesita saber en qué posición del buffer va cada pedazo:
    //   desplazamientos[0] = 0
    //   desplazamientos[1] = tamanos[0]
    //   desplazamientos[2] = tamanos[0] + tamanos[1] ...
    std::string recibido;
    if (rank == 0) {
        int total = 0;
        for (int p = 0; p < num_procesos; ++p) {
            desplazamientos[p] = total;
            total += tamanos[p];
        }
        recibido.resize(total);                   // reservar espacio para todo
    }
    MPI_Gatherv(enviar.data(), mi_tam, MPI_CHAR,  // lo que mando: mi texto
                rank == 0 ? &recibido[0] : nullptr, // dónde se recibe (solo en el 0)
                tamanos.data(), desplazamientos.data(), // cuánto y dónde de cada proceso
                MPI_CHAR, 0, MPI_COMM_WORLD);

    // ---- Paso 4: solo el proceso 0 arma el resultado ----
    if (rank != 0) return "";                     // los demás ya terminaron su parte
    std::vector<Conteo> conteos(k);
    deserializar(recibido, conteos);              // texto -> diccionarios
    return construir_csv(nombres, conteos);
}


// ============================================================================
// REPARTIR LA LISTA DE URLs
// ----------------------------------------------------------------------------
// Solo el proceso 0 lee el archivo de URLs. Para que todos los procesos
// tengan la lista, el proceso 0 la junta en un solo texto y la manda a
// todos con MPI_Bcast (Broadcast = uno le manda lo mismo a todos).
// Primero se manda el tamaño (para que los demás reserven espacio)
// y después el texto.
// ============================================================================
std::vector<std::string> repartir_urls(std::vector<std::string> urls, int rank) {
    std::string juntas;
    if (rank == 0)
        for (const auto& u : urls) juntas += u + '\n';   // "url1\nurl2\nurl3\n"

    int tam = static_cast<int>(juntas.size());
    MPI_Bcast(&tam, 1, MPI_INT, 0, MPI_COMM_WORLD);       // 1) todos reciben el tamaño
    juntas.resize(tam);                                   //    y reservan espacio
    MPI_Bcast(&juntas[0], tam, MPI_CHAR, 0, MPI_COMM_WORLD); // 2) todos reciben el texto

    // Los demás procesos separan el texto de vuelta en una lista
    if (rank != 0) {
        urls.clear();
        std::istringstream in(juntas);
        std::string u;
        while (std::getline(in, u)) if (!u.empty()) urls.push_back(u);
    }
    return urls;
}


// ============================================================================
// MAIN
// ============================================================================
int main(int argc, char* argv[]) {
    MPI_Init(&argc, &argv);                       // arrancar MPI (siempre lo primero)
    curl_global_init(CURL_GLOBAL_DEFAULT);        // arrancar libcurl

    int rank, num_procesos;
    MPI_Comm_rank(MPI_COMM_WORLD, &rank);         // ¿quién soy? (0 .. q-1)
    MPI_Comm_size(MPI_COMM_WORLD, &num_procesos); // ¿cuántos procesos somos? (q)

    // ------------------------------------------------------------------
    // ENTRADA
    // argv[1] = archivo con la lista de libros (por defecto "libros.txt")
    // argv[2] = nombre del CSV de salida      (por defecto "bolsa_palabras.csv")
    // ------------------------------------------------------------------
    std::string archivo_urls = argc > 1 ? argv[1] : "libros.txt";
    std::string salida_csv   = argc > 2 ? argv[2] : "bolsa_palabras.csv";

    // Solo el proceso 0 lee el archivo. Si falla, avisa a todos (ok = 0)
    // para que TODOS terminen; si no, los demás se quedarían esperando.
    std::vector<std::string> urls;
    int ok = 1;
    if (rank == 0) {
        try { urls = leer_urls(archivo_urls); }
        catch (const std::exception& e) { std::cerr << "ERROR: " << e.what() << "\n"; ok = 0; }
        if (ok && urls.empty()) { std::cerr << "ERROR: el archivo no tiene URLs\n"; ok = 0; }
    }
    MPI_Bcast(&ok, 1, MPI_INT, 0, MPI_COMM_WORLD);
    if (!ok) { curl_global_cleanup(); MPI_Finalize(); return 1; }

    urls = repartir_urls(urls, rank);             // ahora todos tienen la lista
    std::vector<std::string> nombres;             // etiquetas de las filas del CSV
    for (const auto& u : urls) nombres.push_back(nombre_libro(u));

    if (rank == 0)
        std::printf("Libros (k): %zu   Procesos (q): %d\n\n", urls.size(), num_procesos);

    // ------------------------------------------------------------------
    // 0) CALENTAMIENTO (no se mide)
    // La primera vez que se accede a un servidor (o a un archivo) es más lenta:
    // hay que resolver el DNS, abrir la conexión segura, llenar cachés, etc.
    // Si no calentamos, la versión que corre primero (la serial) sale
    // perjudicada y el speed-up se infla artificialmente.
    // Así ambas versiones se miden en las mismas condiciones.
    // ------------------------------------------------------------------
    if (rank == 0) {
        std::printf("Calentando (no se mide)...\n");
        for (const auto& u : urls) procesar_libro(u, 0);
    }

    // ------------------------------------------------------------------
    // 1) VERSIÓN SERIAL: solo trabaja el proceso 0; los demás esperan.
    // MPI_Barrier = "nadie sigue hasta que todos lleguen aquí".
    // MPI_Wtime   = reloj de MPI en segundos.
    // ------------------------------------------------------------------
    double tiempo_serial = 0.0;
    std::string csv_serial;
    MPI_Barrier(MPI_COMM_WORLD);
    if (rank == 0) {
        double inicio = MPI_Wtime();
        csv_serial = version_serial(urls, nombres);
        guardar_archivo("bolsa_palabras_serial.csv", csv_serial);
        tiempo_serial = MPI_Wtime() - inicio;
        std::printf("Tiempo serial:   %.4f s\n", tiempo_serial);
    }

    // ------------------------------------------------------------------
    // 2) VERSIÓN PARALELA: trabajan todos los procesos.
    // La barrera asegura que todos empiezan al mismo tiempo.
    // Se mide lo mismo que en la serial: procesar libros + armar y guardar CSV.
    // ------------------------------------------------------------------
    MPI_Barrier(MPI_COMM_WORLD);
    double inicio = MPI_Wtime();
    std::string csv_paralelo = version_paralela(urls, nombres, rank, num_procesos);

    if (rank == 0) {
        guardar_archivo(salida_csv, csv_paralelo);
        double tiempo_paralelo = MPI_Wtime() - inicio;

        // --------------------------------------------------------------
        // 3) RESULTADOS
        // speed-up > 1  -> la paralela es más rápida
        // También comparamos ambas matrices para comprobar que la versión
        // paralela da EXACTAMENTE el mismo resultado que la serial.
        // --------------------------------------------------------------
        std::printf("Tiempo paralelo: %.4f s\n", tiempo_paralelo);
        std::printf("Speed-up:        %.2fx\n\n", tiempo_serial / tiempo_paralelo);
        std::printf("¿Ambas versiones dan la misma matriz? %s\n",
                    csv_serial == csv_paralelo ? "SI" : "NO");
        std::printf("Matriz guardada en: %s\n", salida_csv.c_str());
    }

    curl_global_cleanup();                        // liberar libcurl
    MPI_Finalize();                               // cerrar MPI (siempre lo último)
    return 0;
}

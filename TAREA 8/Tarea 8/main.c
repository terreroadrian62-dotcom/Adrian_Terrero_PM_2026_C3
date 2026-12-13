#include <stdio.h>
#include <stdlib.h>

int main()
{
    printf("Hello world!\n");
    return 0;
}
/*
 * SISTEMA DE PRESTAMOS PARA COMPRA DE VEHICULOS
 * ---------------------------------------------
 * - Listas enlazadas: vehiculos, clientes y pagos de cada cliente
 * - Memoria dinamica: malloc / free en todos los nodos
 * - Persistencia: archivo prestamos.json (escritor y lector JSON propios,
 *   sin librerias externas)
 *
 * Compilar:  gcc prestamos.c -o prestamos -lm
 * Ejecutar:  ./prestamos
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <ctype.h>
#include <time.h>

#define ARCHIVO "prestamos.json"
#define EPS 0.005

/* ====================== ESTRUCTURAS ====================== */

typedef struct Vehiculo {
    int id;
    char marca[40];
    char modelo[40];
    int anio;
    struct Vehiculo *sig;
} Vehiculo;

typedef struct Pago {
    int mes;             /* numero de cuota (1..plazo); 0 = abono */
    char tipo[10];       /* "mensual" o "abono" */
    double monto;
    double interes;
    double capital;
    double saldoDespues;
    char fecha[11];      /* AAAA-MM-DD */
    struct Pago *sig;
} Pago;

typedef struct Cliente {
    int id;
    char nombre[60];
    char cedula[20];
    int idVehiculo;
    double precio;       /* precio del vehiculo */
    double inicial;      /* pago inicial */
    double tasaAnual;    /* % anual */
    int plazo;           /* meses */
    double cuota;        /* cuota mensual fija */
    double saldo;        /* saldo pendiente de capital */
    Pago *pagos;         /* lista enlazada de pagos */
    struct Cliente *sig;
} Cliente;

static Vehiculo *vehiculos = NULL;
static Cliente *clientes = NULL;

/* ====================== UTILIDADES ====================== */

static double redondear(double x) { return round(x * 100.0) / 100.0; }

static void fechaHoy(char *dst) {
    time_t t = time(NULL);
    struct tm *tm = localtime(&t);
    strftime(dst, 11, "%Y-%m-%d", tm);
}

static void leerLinea(const char *msg, char *buf, size_t n) {
    printf("%s", msg);
    if (!fgets(buf, (int)n, stdin)) { buf[0] = '\0'; return; }
    size_t l = strlen(buf);
    if (l > 0 && buf[l - 1] == '\n') buf[l - 1] = '\0';
    else { int c; while ((c = getchar()) != '\n' && c != EOF) {} }
}

static int leerEntero(const char *msg, int min, int max) {
    char buf[64];
    for (;;) {
        leerLinea(msg, buf, sizeof buf);
        char *fin;
        long v = strtol(buf, &fin, 10);
        if (fin != buf && *fin == '\0' && v >= min && v <= max) return (int)v;
        printf("  Valor invalido. Debe ser un entero entre %d y %d.\n", min, max);
    }
}

static double leerReal(const char *msg, double min, double max) {
    char buf[64];
    for (;;) {
        leerLinea(msg, buf, sizeof buf);
        char *fin;
        double v = strtod(buf, &fin);
        if (fin != buf && *fin == '\0' && v >= min && v <= max) return v;
        printf("  Valor invalido. Debe ser un numero entre %.2f y %.2f.\n", min, max);
    }
}

static void leerTextoNoVacio(const char *msg, char *buf, size_t n) {
    for (;;) {
        leerLinea(msg, buf, n);
        if (buf[0] != '\0') return;
        puts("  No puede estar vacio.");
    }
}

static int contieneCI(const char *pajar, const char *aguja) {
    size_t la = strlen(aguja), lp = strlen(pajar);
    if (la == 0) return 1;
    for (size_t i = 0; i + la <= lp; i++) {
        size_t j = 0;
        while (j < la && tolower((unsigned char)pajar[i + j]) == tolower((unsigned char)aguja[j])) j++;
        if (j == la) return 1;
    }
    return 0;
}

static void pausa(void) {
    char b[8];
    leerLinea("\nPresione ENTER para continuar...", b, sizeof b);
}

/* ====================== JSON: ESCRITOR ====================== */

static void jstr(FILE *f, const char *s) {
    fputc('"', f);
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') { fputc('\\', f); fputc(c, f); }
        else if (c == '\n') fputs("\\n", f);
        else if (c == '\t') fputs("\\t", f);
        else if (c < 0x20) fprintf(f, "\\u%04x", c);
        else fputc(c, f);
    }
    fputc('"', f);
}

static void guardar(void) {
    FILE *f = fopen(ARCHIVO ".tmp", "wb");
    if (!f) { puts("ERROR: no se pudo guardar el archivo JSON."); return; }

    fputs("{\n  \"vehiculos\": [", f);
    for (Vehiculo *v = vehiculos; v; v = v->sig) {
        fprintf(f, "%s\n    {\"id\": %d, \"marca\": ", v == vehiculos ? "" : ",", v->id);
        jstr(f, v->marca);
        fputs(", \"modelo\": ", f);
        jstr(f, v->modelo);
        fprintf(f, ", \"anio\": %d}", v->anio);
    }
    fputs("\n  ],\n  \"clientes\": [", f);
    for (Cliente *c = clientes; c; c = c->sig) {
        fprintf(f, "%s\n    {\n      \"id\": %d,\n      \"nombre\": ", c == clientes ? "" : ",", c->id);
        jstr(f, c->nombre);
        fputs(",\n      \"cedula\": ", f);
        jstr(f, c->cedula);
        fprintf(f, ",\n      \"idVehiculo\": %d,\n      \"precio\": %.2f,\n      \"inicial\": %.2f,"
                   "\n      \"tasaAnual\": %.4f,\n      \"plazoMeses\": %d,\n      \"cuota\": %.2f,"
                   "\n      \"saldo\": %.2f,\n      \"pagos\": [",
                c->idVehiculo, c->precio, c->inicial, c->tasaAnual, c->plazo, c->cuota, c->saldo);
        for (Pago *p = c->pagos; p; p = p->sig) {
            fprintf(f, "%s\n        {\"mes\": %d, \"tipo\": ", p == c->pagos ? "" : ",", p->mes);
            jstr(f, p->tipo);
            fprintf(f, ", \"monto\": %.2f, \"interes\": %.2f, \"capital\": %.2f, \"saldoDespues\": %.2f, \"fecha\": ",
                    p->monto, p->interes, p->capital, p->saldoDespues);
            jstr(f, p->fecha);
            fputc('}', f);
        }
        fputs("\n      ]\n    }", f);
    }
    fputs("\n  ]\n}\n", f);
    fclose(f);

    remove(ARCHIVO);
    if (rename(ARCHIVO ".tmp", ARCHIVO) != 0)
        puts("ERROR: no se pudo reemplazar el archivo JSON.");
}

/* ====================== JSON: LECTOR (parser minimo) ====================== */

typedef struct JNode {
    enum { J_NULL, J_BOOL, J_NUM, J_STR, J_ARR, J_OBJ } tipo;
    double num;
    char *str;
    char *key;
    struct JNode *hijo;   /* primer hijo (lista enlazada) */
    struct JNode *sig;    /* hermano */
} JNode;

static void jsaltar(const char **p) { while (isspace((unsigned char)**p)) (*p)++; }

static char *jcadena(const char **p) {
    (*p)++; /* comilla de apertura */
    size_t cap = 32, len = 0;
    char *s = malloc(cap);
    if (!s) return NULL;
    while (**p && **p != '"') {
        char c = *(*p)++;
        if (c == '\\') {
            char e = **p;
            if (!e) break;
            (*p)++;
            switch (e) {
                case 'n': c = '\n'; break;
                case 't': c = '\t'; break;
                case 'r': c = '\r'; break;
                case 'u': for (int i = 0; i < 4 && **p; i++) (*p)++; c = '?'; break;
                default: c = e;
            }
        }
        if (len + 1 >= cap) {
            cap *= 2;
            char *t = realloc(s, cap);
            if (!t) { free(s); return NULL; }
            s = t;
        }
        s[len++] = c;
    }
    if (**p == '"') (*p)++;
    s[len] = '\0';
    return s;
}

static JNode *jvalor(const char **p) {
    jsaltar(p);
    JNode *n = calloc(1, sizeof *n);
    if (!n) return NULL;
    char c = **p;
    if (c == '"') {
        n->tipo = J_STR;
        n->str = jcadena(p);
    } else if (c == '{' || c == '[') {
        n->tipo = (c == '{') ? J_OBJ : J_ARR;
        char fin = (c == '{') ? '}' : ']';
        (*p)++;
        JNode **ult = &n->hijo;
        jsaltar(p);
        while (**p && **p != fin) {
            char *k = NULL;
            if (n->tipo == J_OBJ) {
                jsaltar(p);
                if (**p != '"') break;
                k = jcadena(p);
                jsaltar(p);
                if (**p == ':') (*p)++;
            }
            JNode *h = jvalor(p);
            if (!h) { free(k); break; }
            h->key = k;
            *ult = h;
            ult = &h->sig;
            jsaltar(p);
            if (**p == ',') (*p)++;
            jsaltar(p);
        }
        if (**p == fin) (*p)++;
    } else if (strncmp(*p, "true", 4) == 0) {
        n->tipo = J_BOOL; n->num = 1; *p += 4;
    } else if (strncmp(*p, "false", 5) == 0) {
        n->tipo = J_BOOL; *p += 5;
    } else if (strncmp(*p, "null", 4) == 0) {
        *p += 4;
    } else {
        char *fp;
        n->tipo = J_NUM;
        n->num = strtod(*p, &fp);
        if (fp == *p) (*p)++; else *p = fp;
    }
    return n;
}

static void jliberar(JNode *n) {
    while (n) {
        JNode *s = n->sig;
        jliberar(n->hijo);
        free(n->str);
        free(n->key);
        free(n);
        n = s;
    }
}

static JNode *jget(JNode *o, const char *k) {
    if (!o) return NULL;
    for (JNode *h = o->hijo; h; h = h->sig)
        if (h->key && strcmp(h->key, k) == 0) return h;
    return NULL;
}

static double jnum(JNode *o, const char *k) {
    JNode *h = jget(o, k);
    return (h && h->tipo == J_NUM) ? h->num : 0.0;
}

static void jtxt(JNode *o, const char *k, char *dst, size_t n) {
    JNode *h = jget(o, k);
    if (h && h->tipo == J_STR && h->str) { strncpy(dst, h->str, n - 1); dst[n - 1] = '\0'; }
    else dst[0] = '\0';
}

/* ====================== LISTAS ENLAZADAS: INSERCION ====================== */

static void insertarVehiculo(Vehiculo *v) {
    v->sig = NULL;
    if (!vehiculos) { vehiculos = v; return; }
    Vehiculo *a = vehiculos;
    while (a->sig) a = a->sig;
    a->sig = v;
}

static void insertarCliente(Cliente *c) {
    c->sig = NULL;
    if (!clientes) { clientes = c; return; }
    Cliente *a = clientes;
    while (a->sig) a = a->sig;
    a->sig = c;
}

static void insertarPago(Cliente *c, Pago *p) {
    p->sig = NULL;
    if (!c->pagos) { c->pagos = p; return; }
    Pago *a = c->pagos;
    while (a->sig) a = a->sig;
    a->sig = p;
}

static void liberarPagos(Pago *p) {
    while (p) { Pago *s = p->sig; free(p); p = s; }
}

static void liberarTodo(void) {
    while (vehiculos) { Vehiculo *s = vehiculos->sig; free(vehiculos); vehiculos = s; }
    while (clientes) {
        Cliente *s = clientes->sig;
        liberarPagos(clientes->pagos);
        free(clientes);
        clientes = s;
    }
}

/* ====================== CARGAR DESDE JSON ====================== */

static void cargar(void) {
    FILE *f = fopen(ARCHIVO, "rb");
    if (!f) { puts("No se encontro prestamos.json, se iniciara con datos vacios."); return; }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    rewind(f);
    char *buf = malloc((size_t)sz + 1);
    if (!buf) { fclose(f); return; }
    size_t leidos = fread(buf, 1, (size_t)sz, f);
    buf[leidos] = '\0';
    fclose(f);

    const char *p = buf;
    JNode *raiz = jvalor(&p);
    free(buf);
    if (!raiz) return;

    JNode *av = jget(raiz, "vehiculos");
    if (av) for (JNode *h = av->hijo; h; h = h->sig) {
        Vehiculo *v = calloc(1, sizeof *v);
        if (!v) break;
        v->id = (int)jnum(h, "id");
        jtxt(h, "marca", v->marca, sizeof v->marca);
        jtxt(h, "modelo", v->modelo, sizeof v->modelo);
        v->anio = (int)jnum(h, "anio");
        insertarVehiculo(v);
    }

    JNode *ac = jget(raiz, "clientes");
    if (ac) for (JNode *h = ac->hijo; h; h = h->sig) {
        Cliente *c = calloc(1, sizeof *c);
        if (!c) break;
        c->id = (int)jnum(h, "id");
        jtxt(h, "nombre", c->nombre, sizeof c->nombre);
        jtxt(h, "cedula", c->cedula, sizeof c->cedula);
        c->idVehiculo = (int)jnum(h, "idVehiculo");
        c->precio = jnum(h, "precio");
        c->inicial = jnum(h, "inicial");
        c->tasaAnual = jnum(h, "tasaAnual");
        c->plazo = (int)jnum(h, "plazoMeses");
        c->cuota = jnum(h, "cuota");
        c->saldo = jnum(h, "saldo");
        JNode *ap = jget(h, "pagos");
        if (ap) for (JNode *q = ap->hijo; q; q = q->sig) {
            Pago *pg = calloc(1, sizeof *pg);
            if (!pg) break;
            pg->mes = (int)jnum(q, "mes");
            jtxt(q, "tipo", pg->tipo, sizeof pg->tipo);
            pg->monto = jnum(q, "monto");
            pg->interes = jnum(q, "interes");
            pg->capital = jnum(q, "capital");
            pg->saldoDespues = jnum(q, "saldoDespues");
            jtxt(q, "fecha", pg->fecha, sizeof pg->fecha);
            insertarPago(c, pg);
        }
        insertarCliente(c);
    }
    jliberar(raiz);
    puts("Datos cargados desde prestamos.json.");
}

/* ====================== VEHICULOS ====================== */

static Vehiculo *buscarVehiculoId(int id) {
    for (Vehiculo *v = vehiculos; v; v = v->sig) if (v->id == id) return v;
    return NULL;
}

static int siguienteIdVehiculo(void) {
    int m = 0;
    for (Vehiculo *v = vehiculos; v; v = v->sig) if (v->id > m) m = v->id;
    return m + 1;
}

static void listarVehiculos(void) {
    if (!vehiculos) { puts("  (no hay vehiculos registrados)"); return; }
    printf("  %-4s %-18s %-18s %-6s\n", "ID", "MARCA", "MODELO", "ANIO");
    printf("  ------------------------------------------------\n");
    for (Vehiculo *v = vehiculos; v; v = v->sig)
        printf("  %-4d %-18s %-18s %-6d\n", v->id, v->marca, v->modelo, v->anio);
}

static void agregarVehiculo(void) {
    Vehiculo *v = calloc(1, sizeof *v);
    if (!v) { puts("Sin memoria."); return; }
    v->id = siguienteIdVehiculo();
    leerTextoNoVacio("Marca: ", v->marca, sizeof v->marca);
    leerTextoNoVacio("Modelo: ", v->modelo, sizeof v->modelo);
    v->anio = leerEntero("Anio (1950-2100): ", 1950, 2100);
    insertarVehiculo(v);
    guardar();
    printf("Vehiculo agregado con ID %d.\n", v->id);
}

static void buscarVehiculos(void) {
    char q[40];
    leerTextoNoVacio("Buscar por marca o modelo: ", q, sizeof q);
    int n = 0;
    for (Vehiculo *v = vehiculos; v; v = v->sig)
        if (contieneCI(v->marca, q) || contieneCI(v->modelo, q)) {
            printf("  [%d] %s %s (%d)\n", v->id, v->marca, v->modelo, v->anio);
            n++;
        }
    if (!n) puts("  Sin resultados.");
}

static void eliminarVehiculo(void) {
    listarVehiculos();
    if (!vehiculos) return;
    int id = leerEntero("ID del vehiculo a eliminar (0 = cancelar): ", 0, 1000000);
    if (id == 0) return;
    for (Cliente *c = clientes; c; c = c->sig)
        if (c->idVehiculo == id) {
            printf("No se puede eliminar: el cliente '%s' tiene un prestamo con este vehiculo.\n", c->nombre);
            return;
        }
    for (Vehiculo **pp = &vehiculos; *pp; pp = &(*pp)->sig)
        if ((*pp)->id == id) {
            Vehiculo *borrar = *pp;
            *pp = borrar->sig;
            free(borrar);
            guardar();
            puts("Vehiculo eliminado.");
            return;
        }
    puts("ID no encontrado.");
}

static void menuVehiculos(void) {
    for (;;) {
        puts("\n--- GESTION DE VEHICULOS ---");
        puts("1. Agregar vehiculo");
        puts("2. Listar vehiculos");
        puts("3. Buscar vehiculo");
        puts("4. Eliminar vehiculo");
        puts("0. Volver");
        int op = leerEntero("Opcion: ", 0, 4);
        if (op == 0) return;
        if (op == 1) agregarVehiculo();
        else if (op == 2) listarVehiculos();
        else if (op == 3) buscarVehiculos();
        else eliminarVehiculo();
    }
}

/* ====================== CLIENTES ====================== */

static Cliente *buscarClienteCedula(const char *ced) {
    for (Cliente *c = clientes; c; c = c->sig) if (strcmp(c->cedula, ced) == 0) return c;
    return NULL;
}

static int siguienteIdCliente(void) {
    int m = 0;
    for (Cliente *c = clientes; c; c = c->sig) if (c->id > m) m = c->id;
    return m + 1;
}

static double calcularCuota(double P, double tasaAnual, int n) {
    double r = tasaAnual / 100.0 / 12.0;
    if (r < 1e-12) return redondear(P / n);
    return redondear(P * r / (1.0 - pow(1.0 + r, -n)));
}

static void mostrarCliente(const Cliente *c) {
    const Vehiculo *v = buscarVehiculoId(c->idVehiculo);
    printf("  [%d] %s | Ced: %s | ", c->id, c->nombre, c->cedula);
    if (v) printf("%s %s %d", v->marca, v->modelo, v->anio);
    else printf("(vehiculo no encontrado)");
    printf(" | Cuota: %.2f | Saldo: %.2f\n", c->cuota, c->saldo);
}

static void listarClientes(void) {
    if (!clientes) { puts("  (no hay clientes registrados)"); return; }
    for (Cliente *c = clientes; c; c = c->sig) mostrarCliente(c);
}

static void agregarCliente(void) {
    if (!vehiculos) { puts("Primero debe registrar al menos un vehiculo."); return; }
    Cliente *c = calloc(1, sizeof *c);
    if (!c) { puts("Sin memoria."); return; }

    leerTextoNoVacio("Nombre completo: ", c->nombre, sizeof c->nombre);
    for (;;) {
        leerTextoNoVacio("Cedula: ", c->cedula, sizeof c->cedula);
        if (!buscarClienteCedula(c->cedula)) break;
        puts("  Ya existe un cliente con esa cedula.");
    }

    listarVehiculos();
    for (;;) {
        c->idVehiculo = leerEntero("ID del vehiculo a financiar: ", 1, 1000000);
        if (buscarVehiculoId(c->idVehiculo)) break;
        puts("  Ese ID no existe.");
    }

    c->precio = leerReal("Precio del vehiculo: ", 1.0, 1e12);
    for (;;) {
        c->inicial = leerReal("Pago inicial: ", 0.0, 1e12);
        if (c->inicial < c->precio) break;
        puts("  El inicial debe ser menor que el precio.");
    }
    c->tasaAnual = leerReal("Tasa de interes anual (%): ", 0.0, 200.0);
    c->plazo = leerEntero("Plazo en meses (1-120): ", 1, 120);

    c->id = siguienteIdCliente();
    c->saldo = redondear(c->precio - c->inicial);
    c->cuota = calcularCuota(c->saldo, c->tasaAnual, c->plazo);

    insertarCliente(c);
    guardar();
    printf("\nCliente registrado. Monto financiado: %.2f | Cuota mensual: %.2f\n", c->saldo, c->cuota);
}

static void buscarClientes(void) {
    char q[60];
    leerTextoNoVacio("Buscar por nombre o cedula: ", q, sizeof q);
    int n = 0;
    for (Cliente *c = clientes; c; c = c->sig)
        if (contieneCI(c->nombre, q) || contieneCI(c->cedula, q)) { mostrarCliente(c); n++; }
    if (!n) puts("  Sin resultados.");
}

static void borrarCliente(void) {
    char ced[20];
    leerTextoNoVacio("Cedula del cliente a borrar: ", ced, sizeof ced);
    for (Cliente **pp = &clientes; *pp; pp = &(*pp)->sig)
        if (strcmp((*pp)->cedula, ced) == 0) {
            Cliente *c = *pp;
            printf("Se borrara a '%s' junto con todo su historial de pagos.\n", c->nombre);
            char r[8];
            leerLinea("Confirmar (s/n): ", r, sizeof r);
            if (tolower((unsigned char)r[0]) != 's') { puts("Cancelado."); return; }
            *pp = c->sig;
            liberarPagos(c->pagos);
            free(c);
            guardar();
            puts("Cliente borrado.");
            return;
        }
    puts("No existe un cliente con esa cedula.");
}

static void menuClientes(void) {
    for (;;) {
        puts("\n--- GESTION DE CLIENTES ---");
        puts("1. Agregar cliente (nuevo prestamo)");
        puts("2. Buscar cliente");
        puts("3. Listar clientes");
        puts("4. Borrar cliente");
        puts("0. Volver");
        int op = leerEntero("Opcion: ", 0, 4);
        if (op == 0) return;
        if (op == 1) agregarCliente();
        else if (op == 2) buscarClientes();
        else if (op == 3) listarClientes();
        else borrarCliente();
    }
}

/* ====================== PAGOS ====================== */

static Cliente *seleccionarCliente(void) {
    if (!clientes) { puts("No hay clientes registrados."); return NULL; }
    char ced[20];
    leerTextoNoVacio("Cedula del cliente: ", ced, sizeof ced);
    Cliente *c = buscarClienteCedula(ced);
    if (!c) puts("No existe un cliente con esa cedula.");
    return c;
}

static int mesesPagados(const Cliente *c) {
    int n = 0;
    for (Pago *p = c->pagos; p; p = p->sig) if (p->mes > 0) n++;
    return n;
}

static void pagarCuotaMensual(Cliente *c) {
    if (c->saldo <= EPS) { puts("El prestamo ya esta liquidado."); return; }

    int mes = mesesPagados(c) + 1;
    double interes = redondear(c->saldo * c->tasaAnual / 100.0 / 12.0);
    double monto = c->cuota;
    if (mes >= c->plazo || c->saldo + interes <= monto) monto = redondear(c->saldo + interes);
    double capital = redondear(monto - interes);

    printf("\nCuota #%d de %d\n", mes, c->plazo);
    printf("  Monto a pagar: %.2f\n  Interes:       %.2f\n  Capital:       %.2f\n", monto, interes, capital);
    char r[8];
    leerLinea("Confirmar pago (s/n): ", r, sizeof r);
    if (tolower((unsigned char)r[0]) != 's') { puts("Pago cancelado."); return; }

    Pago *p = calloc(1, sizeof *p);
    if (!p) { puts("Sin memoria."); return; }
    p->mes = mes;
    strcpy(p->tipo, "mensual");
    p->monto = monto;
    p->interes = interes;
    p->capital = capital;
    c->saldo = redondear(c->saldo - capital);
    if (c->saldo < EPS) c->saldo = 0.0;
    p->saldoDespues = c->saldo;
    fechaHoy(p->fecha);
    insertarPago(c, p);
    guardar();
    printf("Pago registrado. Saldo restante: %.2f\n", c->saldo);
    if (c->saldo <= EPS) puts("*** PRESTAMO LIQUIDADO ***");
}

static void registrarAbono(Cliente *c) {
    if (c->saldo <= EPS) { puts("El prestamo ya esta liquidado."); return; }
    printf("Saldo actual: %.2f\n", c->saldo);
    double monto = leerReal("Monto del abono a capital: ", 0.01, 1e12);
    monto = redondear(monto);
    if (monto > c->saldo + EPS) {
        printf("El abono (%.2f) excede el saldo (%.2f).\n", monto, c->saldo);
        return;
    }
    Pago *p = calloc(1, sizeof *p);
    if (!p) { puts("Sin memoria."); return; }
    p->mes = 0;
    strcpy(p->tipo, "abono");
    p->monto = monto;
    p->interes = 0.0;
    p->capital = monto;
    c->saldo = redondear(c->saldo - monto);
    if (c->saldo < EPS) c->saldo = 0.0;
    p->saldoDespues = c->saldo;
    fechaHoy(p->fecha);
    insertarPago(c, p);
    guardar();
    printf("Abono registrado. Nuevo saldo: %.2f\n", c->saldo);
    if (c->saldo <= EPS) puts("*** PRESTAMO LIQUIDADO ***");
}

static void menuPagos(void) {
    for (;;) {
        puts("\n--- PAGOS ---");
        puts("1. Pagar cuota mensual");
        puts("2. Registrar abono a capital");
        puts("0. Volver");
        int op = leerEntero("Opcion: ", 0, 2);
        if (op == 0) return;
        Cliente *c = seleccionarCliente();
        if (!c) continue;
        mostrarCliente(c);
        if (op == 1) pagarCuotaMensual(c);
        else registrarAbono(c);
    }
}

/* ====================== REPORTE ====================== */

static void reporteEstado(void) {
    Cliente *c = seleccionarCliente();
    if (!c) return;
    const Vehiculo *v = buscarVehiculoId(c->idVehiculo);

    puts("\n==================== ESTADO DE PAGO ====================");
    printf("Cliente:   %s (Ced: %s)\n", c->nombre, c->cedula);
    if (v) printf("Vehiculo:  %s %s %d\n", v->marca, v->modelo, v->anio);
    printf("Precio: %.2f | Inicial: %.2f | Financiado: %.2f\n", c->precio, c->inicial, c->precio - c->inicial);
    printf("Tasa anual: %.2f%% | Plazo: %d meses | Cuota: %.2f\n\n", c->tasaAnual, c->plazo, c->cuota);

    printf("%-5s %-14s %-11s %-10s %-11s %-12s\n", "MES", "ESTADO", "PAGADO", "INTERES", "CAPITAL", "SALDO");
    puts("---------------------------------------------------------------");

    double totalPagado = 0, totalAbonos = 0;
    int pagadas = 0;
    for (int m = 1; m <= c->plazo; m++) {
        Pago *enc = NULL;
        for (Pago *p = c->pagos; p; p = p->sig)
            if (p->mes == m) { enc = p; break; }
        if (enc) {
            printf("%-5d %-14s %-11.2f %-10.2f %-11.2f %-12.2f\n", m, "[X] PAGADO",
                   enc->monto, enc->interes, enc->capital, enc->saldoDespues);
            pagadas++;
        } else if (c->saldo <= EPS) {
            printf("%-5d %-14s %-11s %-10s %-11s %-12s\n", m, "[-] LIQUIDADO", "-", "-", "-", "0.00");
        } else {
            printf("%-5d %-14s %-11.2f %-10s %-11s %-12s\n", m, "[ ] PENDIENTE", c->cuota, "-", "-", "-");
        }
    }

    int hayAbonos = 0;
    for (Pago *p = c->pagos; p; p = p->sig) {
        if (p->mes > 0) totalPagado += p->monto;
        else {
            if (!hayAbonos) {
                puts("\nAbonos a capital:");
                hayAbonos = 1;
            }
            printf("  %s  abono: %.2f  (saldo despues: %.2f)\n", p->fecha, p->monto, p->saldoDespues);
            totalAbonos += p->monto;
        }
    }

    puts("\n---------------------------------------------------------");
    printf("Cuotas pagadas:        %d de %d\n", pagadas, c->plazo);
    printf("Total en cuotas:       %.2f\n", totalPagado);
    printf("Total en abonos:       %.2f\n", totalAbonos);
    printf("SALDO PENDIENTE:       %.2f\n", c->saldo);
    if (c->saldo <= EPS) puts("ESTADO: PRESTAMO LIQUIDADO");
    puts("=========================================================");
}

/* ====================== MAIN ====================== */

int main(void) {
    cargar();
    for (;;) {
        puts("\n========= PRESTAMOS DE VEHICULOS =========");
        puts("1. Gestion de vehiculos (marca, modelo, anio)");
        puts("2. Gestion de clientes");
        puts("3. Pagos (mensuales y abonos)");
        puts("4. Reporte de estado de pago");
        puts("0. Salir");
        int op = leerEntero("Opcion: ", 0, 4);
        if (op == 0) break;
        if (op == 1) menuVehiculos();
        else if (op == 2) menuClientes();
        else if (op == 3) menuPagos();
        else { reporteEstado(); pausa(); }
    }
    guardar();
    liberarTodo();
    puts("Datos guardados. Hasta luego.");
    return 0;
}

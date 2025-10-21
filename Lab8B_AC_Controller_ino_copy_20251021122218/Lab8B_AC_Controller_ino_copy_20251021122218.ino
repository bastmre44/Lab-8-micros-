/* ============================================================
 * LABORATORIO 8B - Sistema de Control de Aire Acondicionado
 * ESP8266 + BMP280 + Blynk + Google Sheets
 *Mishell Ciprian 
 *Adriana Martinez 
 *Pablo Cabrera
 *Belen Monterroso
 * ============================================================
 */
 //credenciales de BLYNK
#define BLYNK_TEMPLATE_ID "TMPL2_9H5RiH0"
#define BLYNK_TEMPLATE_NAME "AC Controller"
#define BLYNK_AUTH_TOKEN "zIe-LGan_jcW-oQWmsGRxq6J1EeivhiV"

 //Librerias

#include <ESP8266WiFi.h>
#include <BlynkSimpleEsp8266.h>
#include <Wire.h>
#include <Adafruit_BMP280.h>
#include <Adafruit_Sensor.h>
#include <ESP8266HTTPClient.h>
#include <WiFiClientSecure.h>



//credenciales WIFI
char ssid[] = "Elvira";
char pass[] = "Bastet45";

//URL Google Sheets 

const char* googleScriptURL = "https://script.google.com/macros/s/AKfycbya6mVmgjLVpJzBYa_5ysDXhk15ge5uA4h2PgW0BHxKzJlTBCltBZqUwU17FMr0D-xwyg/exec";

//definicion de pines 
//sensor bmp280
#define SDA_PIN D2 //GPIO4
#define SCL_PIN D1 // GPIO5 

//LED para representar el AC
#define LED_AC D5 // GPIO14 pwd

//botones fisicos 
#define BTN_ONOFF D6 //GPIO12
#define BTN_BAJO D7 //GPIO13
#define BTN_MEDIO D3 //GPIO0
#define BTN_ALTO D4  //GPIO2

//variables globales 

//objeto del sensor BMP280 
Adafruit_BMP280 bmp;

//objeto timer blynk 
BlynkTimer timer;

//variables de estado del sistema 
bool acEncendido = false; //estado del AC
bool acBloqueado = true; //bloqueado hasta alcanzar umbral
int modoActual = 1; // 1=bajo, 2=medio, 3=alto 
float temperatura = 0.0; //temperatura actual del sensor 

//constantes del sistema 
const float UMBRAL_TEMP = 30.0; //temperatura minima para desbloquear el AC
const int PWM_BAJO = 51; //20% de 255
const int PWM_MEDIO = 153; //60% de 255
const int PWM_ALTO = 255; //100% de 255

//variables para debounce de botones 
unsigned long ultimoDebounce[4] = {0, 0, 0, 0};  // Para cada botón
int estadoAnterior[4] = {HIGH, HIGH, HIGH, HIGH}; // Estado previo (pull-up)
const unsigned long DEBOUNCE_DELAY = 50;          // 50ms de debounce

//variables para el logging a la google sheet
unsigned long ultimoLog = 0;
const unsigned long INTERVALO_LOG = 60000; //60 segundos 

//variables para actualizar blynk 
unsigned long ultimaActualizacionBlynk = 0;
const unsigned long INTERVALO_BLYNK = 2000; //2 segundos 


//                              Config incial 

void setup() {
  //inicializar comunicacion serial 
  Serial.begin(115200);
  delay(1000);
  Serial.println("\n=================================");
  Serial.println("Sistema AC Controller - Lab 8B");
  Serial.println("=================================");

  //pines de botones 
  pinMode(BTN_ONOFF, INPUT_PULLUP);
  pinMode(BTN_BAJO, INPUT_PULLUP);
  pinMode(BTN_MEDIO, INPUT_PULLUP);
  pinMode(BTN_ALTO, INPUT_PULLUP);

  //configuracion pin del led 
  pinMode(LED_AC, OUTPUT);
  analogWrite(LED_AC, 0); //iniciar apagado 

  //inicializar I2C para el BMP280
  Wire.begin(SDA_PIN, SCL_PIN);

  //Inicializar sensor BMP280 
  Serial.print("Inicializando BMP280... "); 
  if (!bmp.begin(0x76)) {
    Serial.println ("ERROR!");
    Serial.println("No se encontró el sensor BMP280");
    Serial.println("Verifica las conexiones I2C");
    while (1) delay(10); //detener ejecucion

  }
  Serial.println("OK!");

  // Configuración del sensor BMP280
  bmp.setSampling(Adafruit_BMP280::MODE_NORMAL,     // Modo de operación
                  Adafruit_BMP280::SAMPLING_X2,     // Temp. oversampling
                  Adafruit_BMP280::SAMPLING_X16,    // Pressure oversampling
                  Adafruit_BMP280::FILTER_X16,      // Filtrado
                  Adafruit_BMP280::STANDBY_MS_500); // Standby time
  
  // Conectar a WiFi y Blynk
  Serial.print("Conectando a WiFi: ");
  Serial.println(ssid);
  Blynk.begin(BLYNK_AUTH_TOKEN, ssid, pass);
  
  // Esperar conexión
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWiFi Conectado!");
  Serial.print("IP: ");
  Serial.println(WiFi.localIP());
  
  // Configurar timers de Blynk
  timer.setInterval(INTERVALO_BLYNK, actualizarBlynk);
  timer.setInterval(1000L, verificarUmbral); // Cada 1 segundo
  
  Serial.println("=================================");
  Serial.println("Sistema listo!");
  Serial.println("=================================\n");
}

//funciones principales 
bool leerSensor() {
  // Leer temperatura del sensor
  float tempActual = bmp.readTemperature();
  
  // Validar lectura (evitar valores absurdos)
  if (tempActual < -10.0 || tempActual > 60.0) {
    Serial.println("⚠️ Lectura de temperatura fuera de rango");
    return false;
  }
  
  // Actualizar variable global
  temperatura = tempActual;
  
  return true;
}

// ============== FUNCIÓN 2: VERIFICAR UMBRAL ==============
void verificarUmbral() {
  // Leer sensor
  leerSensor();
  
  // Verificar umbral de temperatura
  if (temperatura >= UMBRAL_TEMP) {
    // Temperatura alcanzada, desbloquear AC
    if (acBloqueado) {
      acBloqueado = false;
      Serial.print("✅ AC DESBLOQUEADO - Temp: ");
      Serial.print(temperatura);
      Serial.println("°C");
    }
  } else {
    // Temperatura por debajo del umbral, bloquear AC
    if (!acBloqueado) {
      Serial.print("🔒 AC BLOQUEADO - Temp: ");
      Serial.print(temperatura);
      Serial.print("°C (Umbral: ");
      Serial.print(UMBRAL_TEMP);
      Serial.println("°C)");
    }
    acBloqueado = true;
    acEncendido = false;  // Forzar apagado
    
    // Actualizar Blynk
    Blynk.virtualWrite(V0, 0);
  }
}

// ============== FUNCIÓN 3: LEER BOTONES LOCALES ==============
void leerBotonesLocales() {
  // Array de pines de botones
  int pines[4] = {BTN_ONOFF, BTN_BAJO, BTN_MEDIO, BTN_ALTO};
  
  // Leer cada botón con debounce
  for (int i = 0; i < 4; i++) {
    int estadoActual = digitalRead(pines[i]);
    
    // Verificar si cambió el estado
    if (estadoActual != estadoAnterior[i]) {
      ultimoDebounce[i] = millis();
    }
    
    // Verificar si pasó el tiempo de debounce
    if ((millis() - ultimoDebounce[i]) > DEBOUNCE_DELAY) {
      // Si el botón está presionado (LOW porque es pull-up)
      if (estadoActual == LOW && estadoAnterior[i] == HIGH) {
        
        // Verificar que el AC no esté bloqueado (excepto para ON/OFF)
        if (i == 0) {
          // BOTÓN ON/OFF (toggle)
          acEncendido = !acEncendido;
          Serial.print("🔘 Botón ON/OFF: ");
          Serial.println(acEncendido ? "ENCENDIDO" : "APAGADO");
          Blynk.virtualWrite(V0, acEncendido);
          
        } else if (!acBloqueado) {
          // BOTONES DE MODO (solo si no está bloqueado)
          if (i == 1) {
            // BOTÓN BAJO
            modoActual = 1;
            acEncendido = true;
            Serial.println("🔘 Modo: BAJO (20%)");
            Blynk.virtualWrite(V1, HIGH);
            Blynk.virtualWrite(V2, LOW);
            Blynk.virtualWrite(V3, LOW);
            Blynk.virtualWrite(V0, HIGH);
          } 
          else if (i == 2) {
            // BOTÓN MEDIO
            modoActual = 2;
            acEncendido = true;
            Serial.println("🔘 Modo: MEDIO (60%)");
            Blynk.virtualWrite(V1, LOW);
            Blynk.virtualWrite(V2, HIGH);
            Blynk.virtualWrite(V3, LOW);
            Blynk.virtualWrite(V0, HIGH);
          } 
          else if (i == 3) {
            // BOTÓN ALTO
            modoActual = 3;
            acEncendido = true;
            Serial.println("🔘 Modo: ALTO (100%)");
            Blynk.virtualWrite(V1, LOW);
            Blynk.virtualWrite(V2, LOW);
            Blynk.virtualWrite(V3, HIGH);
            Blynk.virtualWrite(V0, HIGH);
          }
        } else {
          Serial.println("⚠️ AC bloqueado - Temp insuficiente");
        }
      }
    }
    
    estadoAnterior[i] = estadoActual;
  }
}
// ============== FUNCIÓN 4: APLICAR MODO AC ==============
void aplicarModoAC() {
  // Verificar si el AC debe estar encendido
  if (acEncendido && !acBloqueado) {
    // AC operando, aplicar PWM según modo
    switch (modoActual) {
      case 1:  // BAJO
        analogWrite(LED_AC, PWM_BAJO);
        break;
      case 2:  // MEDIO
        analogWrite(LED_AC, PWM_MEDIO);
        break;
      case 3:  // ALTO
        analogWrite(LED_AC, PWM_ALTO);
        break;
    }
  } else {
    // AC apagado o bloqueado
    analogWrite(LED_AC, 0);
  }
}

// ============== FUNCIÓN 5: ACTUALIZAR BLYNK ==============
void actualizarBlynk() {
  // Enviar temperatura
  Blynk.virtualWrite(V4, temperatura);
  
  // Calcular y enviar porcentaje de intensidad
  int porcentaje = 0;
  if (acEncendido && !acBloqueado) {
    switch (modoActual) {
      case 1: porcentaje = 20; break;
      case 2: porcentaje = 60; break;
      case 3: porcentaje = 100; break;
    }
  }
  Blynk.virtualWrite(V5, porcentaje);
  
  // Mostrar en Serial
  Serial.print("📊 Temp: ");
  Serial.print(temperatura);
  Serial.print("°C | AC: ");
  Serial.print(acEncendido ? "ON" : "OFF");
  Serial.print(" | Modo: ");
  Serial.print(modoActual);
  Serial.print(" | Intensidad: ");
  Serial.print(porcentaje);
  Serial.println("%");
}

// ============== FUNCIÓN 6: GUARDAR EN GOOGLE SHEETS ==============
void guardarHistorico() {
  // Verificar si es momento de guardar
  if ((millis() - ultimoLog) >= INTERVALO_LOG) {
    
    // Solo guardar si hay conexión WiFi
    if (WiFi.status() == WL_CONNECTED) {
      
      WiFiClientSecure client;
      client.setInsecure(); // Para HTTPS sin certificado
      
      HTTPClient http;
      
      // Preparar datos
      String timestamp = obtenerFechaHora();
      String estado = acEncendido ? "ON" : "OFF";
      String modo = obtenerTextoModo();
      int porcentaje = calcularPorcentaje();
      
      // Construir URL con parámetros
      String url = String(googleScriptURL);
      url += "?timestamp=" + timestamp;
      url += "&temp=" + String(temperatura, 1);
      url += "&estado=" + estado;
      url += "&modo=" + modo;
      url += "&porcentaje=" + String(porcentaje);
      
      // Enviar petición
      http.begin(client, url);
      int httpCode = http.GET();
      
      if (httpCode > 0) {
        String response = http.getString();
        Serial.println("✅ Datos guardados en Google Sheets");
        Serial.println("   Respuesta: " + response);
      } else {
        Serial.println("❌ Error al guardar en Google Sheets");
      }
      
      http.end();
    }
    
    // Actualizar marcador de tiempo
    ultimoLog = millis();
  }
}

// ============== FUNCIONES AUXILIARES ==============

// Obtener fecha y hora (simulada, puedes mejorar con NTP)
String obtenerFechaHora() {
  unsigned long segundos = millis() / 1000;
  unsigned long minutos = segundos / 60;
  unsigned long horas = minutos / 60;
  
  segundos = segundos % 60;
  minutos = minutos % 60;
  horas = horas % 24;
  
  String fecha = "2025-10-20 ";
  if (horas < 10) fecha += "0";
  fecha += String(horas) + ":";
  if (minutos < 10) fecha += "0";
  fecha += String(minutos) + ":";
  if (segundos < 10) fecha += "0";
  fecha += String(segundos);
  
  return fecha;
}

// Obtener texto del modo actual
String obtenerTextoModo() {
  if (!acEncendido) return "-";
  switch (modoActual) {
    case 1: return "BAJO";
    case 2: return "MEDIO";
    case 3: return "ALTO";
    default: return "BAJO";
  }
}

// Calcular porcentaje de intensidad
int calcularPorcentaje() {
  if (!acEncendido || acBloqueado) return 0;
  switch (modoActual) {
    case 1: return 20;
    case 2: return 60;
    case 3: return 100;
    default: return 0;
  }
}
// ============== FUNCIONES DE BLYNK ==============

// Función para recibir comando ON/OFF desde Blynk
BLYNK_WRITE(V0) {
  int valor = param.asInt();
  
  if (!acBloqueado) {
    acEncendido = valor;
    Serial.print("📱 Blynk ON/OFF: ");
    Serial.println(acEncendido ? "ENCENDIDO" : "APAGADO");
  } else {
    // Si está bloqueado, rechazar y notificar
    Blynk.virtualWrite(V0, 0);
    Serial.println("⚠️ Comando rechazado: AC bloqueado por temperatura");
  }
}

// Función para recibir comando MODO BAJO desde Blynk
BLYNK_WRITE(V1) {
  int valor = param.asInt();
  
  if (valor == 1 && !acBloqueado) {
    modoActual = 1;
    acEncendido = true;
    Serial.println("📱 Blynk: Modo BAJO (20%)");
    
    // Desactivar otros modos
    Blynk.virtualWrite(V2, 0);
    Blynk.virtualWrite(V3, 0);
    Blynk.virtualWrite(V0, 1);
  } else if (acBloqueado) {
    Blynk.virtualWrite(V1, 0);
    Serial.println("⚠️ Comando rechazado: AC bloqueado");
  }
}

// Función para recibir comando MODO MEDIO desde Blynk
BLYNK_WRITE(V2) {
  int valor = param.asInt();
  
  if (valor == 1 && !acBloqueado) {
    modoActual = 2;
    acEncendido = true;
    Serial.println("📱 Blynk: Modo MEDIO (60%)");
    
    // Desactivar otros modos
    Blynk.virtualWrite(V1, 0);
    Blynk.virtualWrite(V3, 0);
    Blynk.virtualWrite(V0, 1);
  } else if (acBloqueado) {
    Blynk.virtualWrite(V2, 0);
    Serial.println("⚠️ Comando rechazado: AC bloqueado");
  }
}

// Función para recibir comando MODO ALTO desde Blynk
BLYNK_WRITE(V3) {
  int valor = param.asInt();
  
  if (valor == 1 && !acBloqueado) {
    modoActual = 3;
    acEncendido = true;
    Serial.println("📱 Blynk: Modo ALTO (100%)");
    
    // Desactivar otros modos
    Blynk.virtualWrite(V1, 0);
    Blynk.virtualWrite(V2, 0);
    Blynk.virtualWrite(V0, 1);
  } else if (acBloqueado) {
    Blynk.virtualWrite(V3, 0);
    Serial.println("⚠️ Comando rechazado: AC bloqueado");
  }
}

// ============== LOOP PRINCIPAL ==============
void loop() {
  // 1. Mantener conexión con Blynk
  Blynk.run();
  
  // 2. Ejecutar timers de Blynk
  timer.run();
  
  // 3. Leer botones físicos
  leerBotonesLocales();
  
  // 4. Aplicar modo al LED
  aplicarModoAC();
  
  // 5. Guardar histórico (se ejecuta según intervalo)
  guardarHistorico();
  
  // Pequeña pausa para estabilidad
  delay(10);
}



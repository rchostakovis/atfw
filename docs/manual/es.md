# Manual del usuario

**atfw (Another Tiny Firewall)** es un firewall para Windows 10 y 11 (64 bits) que **bloquea todo programa hasta que usted lo permita**. Nada usa la red sin su permiso: usted decide, programa por programa, quién puede conectarse.

> **Atención:** justo después de la instalación, **ningún programa llega a la red**, ni siquiera el navegador. Es a propósito. Lea [Primeros pasos](#primeros-pasos) antes de instalar.

## Cómo funciona atfw

- **Bloquea todo de forma predeterminada**, en los dos sentidos: lo que sale de este equipo hacia la red (**salida**) y lo que llega desde la red (**entrada**), en IPv4 e IPv6.
- **Solo pasa lo que una regla permite.** Una regla indica qué programa puede usar la red, con qué protocolo (TCP, UDP, ICMP) y en qué puertos; también puede limitar las direcciones.
- **Reconoce cada programa por el contenido de su archivo** (su huella SHA-256), no solo por el nombre. Si el archivo cambia, por una actualización o por una manipulación, el permiso deja de valer y atfw vuelve a preguntar.
- **Avisa cuando bloquea** un programa, y usted lo permite o lo deniega en el momento.
- Las respuestas a las conexiones que este equipo inició pasan automáticamente: permitir la salida del navegador basta para que las páginas carguen.
- Funciona **junto con el Firewall de Windows**, que sigue activo. Una conexión solo pasa si ambos la permiten.

atfw tiene tres partes:

| Parte | Qué hace |
|---|---|
| **AtfwService** | Servicio de Windows que aplica las reglas. Siempre en ejecución, sin ventana. |
| **AtfwUI** | El icono del área de notificación, los avisos de bloqueo y la ventana de reglas. |
| **atfw.exe** | La línea de comandos, para administración y emergencias. |

## Requisitos

- Windows 10 u 11, 64 bits (x64).
- Una cuenta de **administrador** para instalar y para crear o cambiar reglas.

## Instalación

1. Ejecute el instalador `atfw-setup-<versión>.exe` y confirme la solicitud de permiso de Windows (UAC).
2. Elija el idioma. El idioma elegido también será el idioma de AtfwUI.
3. Lea la licencia (GNU GPL v3) y acéptela.
4. Elija las tareas:
   - **Iniciar AtfwUI con Windows**: recomendado, porque AtfwUI es la que muestra los avisos de bloqueo.
   - **Agregar atfw.exe al PATH**: permite escribir `atfw` en cualquier símbolo del sistema.
   - **Crear un acceso directo en el escritorio**.
5. Lea el aviso **Antes de instalar** y haga clic en **Instalar**.
6. Al final, deje marcado **Abrir AtfwUI**.

atfw se instala en `C:\Program Files\atfw`. No es posible elegir otra carpeta: en `Program Files` solo los administradores pueden cambiar los archivos, lo que protege el firewall.

## Primeros pasos

En cuanto termina la instalación, todo queda bloqueado. Para volver a usar la red, permita los programas que usa, uno a la vez:

1. Abra el navegador e intente abrir un sitio web.
2. Aparece el aviso **Conexión bloqueada** en la esquina de la pantalla, con el nombre del programa y lo que intentó hacer.
3. Haga clic en **Permitir…**. Se abre el asistente de reglas, ya completado con una sugerencia. Para un navegador: TCP, puertos 80 y 443, con **Permitir también UDP 443 (HTTP/3, QUIC)** marcado. Si el navegador también intentó consultar el DNS directamente, aparece marcada la opción **Permitir también DNS (UDP 53)**.
4. Haga clic en **Permitir** y confirme la solicitud de permiso de Windows (UAC).
5. Vuelva a cargar la página.

Repita con los demás programas que usan internet: correo, mensajería, juegos, sincronización de archivos. Cada uno muestra su propio aviso la primera vez que intenta conectarse.

> **Consejo:** en los primeros días, abra sus programas habituales uno por uno y permita lo que aparezca. Después, los avisos se vuelven raros.

Lo que ya funciona sin hacer nada: el propio equipo (loopback), la obtención de una dirección en la red (DHCP, DHCPv6, ICMPv6) y la resolución de nombres (DNS). Consulte [Reglas incluidas en atfw](#reglas-incluidas-en-atfw).

## El icono del área de notificación

El icono de AtfwUI (un escudo con un muro de ladrillos) está junto al reloj:

- **Azul**: conectado al servicio; el firewall funciona y los avisos llegan.
- **Rojo**: usted bloqueó todo. Consulte [Bloquear todo](#bloquear-todo).
- **Naranja**: usted permitió todo. Consulte [Permitir todo](#permitir-todo).
- **Gris**: sin conexión con el servicio. Si el servicio está detenido, **la red queda bloqueada**. Consulte [Problemas frecuentes](#problemas-frecuentes).

Haga doble clic en el icono para abrir la ventana. Con el botón derecho están **Abrir**, **Manual del usuario**, **Bloquear todo**, **Permitir todo…**, **Volver a la normalidad** y **Salir**. Salir solo cierra AtfwUI: el firewall sigue funcionando, pero usted deja de recibir los avisos.

## El aviso de bloqueo

Cuando un programa intenta conectarse y no hay una regla para él, aparece el aviso **Conexión bloqueada**. Muestra el programa, la descripción y la empresa que declara el propio archivo (por ejemplo, "Background Task Host · Microsoft Corporation"), la ruta de su archivo y lo que intentó hacer (por ejemplo, "conectarse a 203.0.113.10 (TCP 443)"). Si el programa lo intentó varias veces, el aviso indica cuántas.

> **Atención:** la descripción y la empresa las escribe quien hizo el programa, y atfw no las verifica. Un programa malicioso puede decir que es de "Microsoft". En caso de duda, mire la ruta del archivo: los programas de Windows están en `C:\Windows`. Si intentó destinos diferentes, los muestra todos, por ejemplo "Intentó: TCP 443, UDP 443, UDP 53." El asistente que abre **Permitir…** parte del intento más útil (la web va antes que el DNS) y ofrece los demás como opciones.

Después de permitir un programa, sus bloqueos ocurridos antes de la regla no muestran otro aviso. Si el programa intenta un destino que la regla no cubre, aparece un aviso nuevo.

| Botón | Qué hace |
|---|---|
| **Permitir…** | Abre el asistente para crear una regla para el programa. |
| **No permitir** | El programa sigue bloqueado y **ya no muestra avisos**. Pasa a la lista **Programas denegados**, de donde puede quitarlo más tarde. |
| **Decidir después** | Cierra el aviso. El mismo programa no mostrará otro aviso durante 30 minutos. |

Si se bloquean varios programas a la vez, aparece un aviso por vez, con la indicación "+N en espera".

No todos los bloqueos muestran aviso. No lo muestran:

- las conexiones de **entrada** (que llegan desde la red);
- los **servicios de Windows** que se ejecutan dentro de `svchost.exe` y el proceso **System**: consulte [Servicios de Windows](#servicios-de-windows);
- los programas de la lista **Programas denegados**;
- las conexiones a direcciones de **multicast o broadcast** (descubrimiento de dispositivos en la red local, como mDNS, SSDP y LLMNR). Siguen bloqueadas; solo no muestran aviso.

Todos los bloqueos, con o sin aviso, aparecen en la pestaña **Bloqueos**. Para desactivar los avisos, desmarque **Mostrar avisos de bloqueo** en la pestaña **Estado**.

## La ventana de AtfwUI

### Reglas

Todas las reglas, con nombre, dirección, protocolo, puertos y programas. La columna **Activa** indica si la regla está vigente. Hay cuatro tipos de reglas:

| Tipo | Qué son |
|---|---|
| **Sistema** | Lo básico para que la red funcione (loopback, DHCP, ICMPv6). Desactivar una de ellas puede cortar la red, por eso atfw pregunta antes. |
| **Predeterminadas** | Vienen activadas (DNS). |
| **Catálogo** | Listas para usar, pero desactivadas: actívelas solo si las necesita. |
| **Usuario** | Las que usted creó. |

Botones: **Activar / desactivar**, **Nueva regla…**, **Modificar…** y **Eliminar**. Las reglas incluidas en atfw (Sistema, Predeterminadas y Catálogo) solo se pueden activar o desactivar, no modificar ni eliminar.

### Programas denegados

Los programas que recibieron **No permitir**. Siguen bloqueados y no muestran avisos. La lista indica cuándo se denegó cada uno y cuántos bloqueos tuvo desde entonces.

- **Permitir…** abre el asistente para crear una regla para el programa; al guardarla, sale de la lista.
- **Quitar de la lista** hace que el próximo bloqueo vuelva a mostrar un aviso, sin permitir el programa.

### Bloqueos

El registro de las conexiones bloqueadas, agrupadas por programa y destino, con la descripción del programa, cuántas veces ocurrieron y cuándo fue la última. Seleccione una línea y haga clic en **Permitir…** para crear una regla a partir de ella, o en **No permitir** para denegar el programa. **Borrar registros** elimina el registro de bloqueos; las reglas y los programas denegados no cambian.

### Estado

El estado del servicio (en ejecución o detenido, versión), cuántas reglas están activas, cuántos filtros están aplicados en Windows y los avisos del servicio. Aquí también están las opciones:

- **Mostrar avisos de bloqueo (Permitir / No permitir)**;
- **Iniciar con Windows (en la bandeja), para este usuario**;
- **Idioma**: English, Português (Brasil) o Español;
- **Atajo para bloquear todo**.

## Bloquear todo

Si algo parece ir mal (un programa sospechoso, un posible virus), corte la red de **todos** los programas a la vez, incluidos los permitidos:

- pulse **Ctrl+Alt+Shift+B**, desde cualquier programa; o
- haga clic en **Bloquear todo**, en la parte superior de la ventana de AtfwUI o en el menú del icono (botón derecho).

El bloqueo se aplica al instante, sin pedir permiso. El icono se pone rojo y los avisos de bloqueo se detienen; lo que se bloquee sigue apareciendo en la pestaña **Bloqueos**. Solo continúa el tráfico dentro del propio equipo.

Para volver, haga clic en **Volver a la normalidad** y confirme la solicitud de permiso de Windows (UAC). Sus reglas no se eliminan y vuelven a aplicarse como antes. El bloqueo **continúa después de reiniciar** el equipo, hasta que usted vuelva a la normalidad.

El atajo solo bloquea, nunca permite, y solo funciona con AtfwUI abierta (el icono junto al reloj). Para cambiarlo o desactivarlo, use **Atajo para bloquear todo** en la pestaña **Estado**.

## Permitir todo

Para averiguar si es atfw lo que impide funcionar a un programa, o para resolver algo rápido, puede permitir todo por un tiempo: haga clic en **Permitir todo…**, en la parte superior de la ventana de AtfwUI o en el menú del icono, confirme y acepte la solicitud de permiso de Windows (UAC).

> **Atención:** con todo permitido, **atfw no protege el equipo**: cualquier programa, incluso uno malicioso, usa la red sin regla y sin avisos. Solo el Firewall de Windows sigue aplicándose. Úselo el menor tiempo posible.

El icono se pone naranja. Para volver, haga clic en **Volver a la normalidad**; sus reglas vuelven a aplicarse como antes. Si lo olvida, atfw vuelve a la normalidad por sí solo cuando el equipo se reinicie. El atajo de [Bloquear todo](#bloquear-todo) también funciona con todo permitido.

## Crear y modificar reglas

El asistente de reglas se abre desde **Permitir…** en el aviso, **Permitir…** en la pestaña Bloqueos, y **Nueva regla…** o **Modificar…** en la pestaña Reglas.

| Campo | Qué significa |
|---|---|
| **Nombre** | Un nombre para reconocer la regla. |
| **Programa** | **Archivo (.exe)**: un programa concreto (recomendado). **Servicio de Windows**: el nombre corto del servicio, por ejemplo `wuauserv`. **Cualquier programa**: no recomendado, porque cualquier programa, incluido un malware, podría usar la regla. |
| **Dirección** | **Salida** (este equipo → red), **Entrada** (red → este equipo) o **Ambas**. |
| **Protocolo** | TCP, UDP, TCP y UDP, ICMP, ICMPv6 o Cualquiera. |
| **Puertos remotos** | Para salida: los puertos del servidor (por ejemplo `443`). |
| **Puertos locales** | Para entrada: los puertos de este equipo que reciben la conexión. |
| **Tipos ICMP** | Para ICMP e ICMPv6: los tipos de mensaje (por ejemplo `8` para ping). |
| **Direcciones remotas** | Opcional: limita la regla a ciertas direcciones. |

Formatos aceptados:

- Puertos: `443`, `80, 443` o `1024-65535`. Vacío = cualquier puerto.
- Direcciones: `192.168.1.10`, `10.0.0.0/8` o `2001:db8::/32`, separadas por comas. Vacío = cualquier dirección.

Para guardar, Windows pide permiso de administrador (UAC). Denegar un programa (**No permitir**) y quitarlo de la lista de denegados no lo piden.

## Reglas incluidas en atfw

Activadas desde la instalación:

| Regla | Tipo | Qué permite |
|---|---|---|
| Loopback | Sistema | El tráfico dentro del propio equipo (127.0.0.1, ::1). |
| DHCP (salida y entrada) | Sistema | Obtener una dirección IPv4 en la red. |
| DHCPv6 | Sistema | Obtener una dirección IPv6 en la red. |
| ICMPv6 esencial | Sistema | Mensajes de error y descubrimiento de vecinos; IPv6 no funciona sin ellos. |
| DNS | Predeterminadas | Resolución de nombres por el cliente DNS de Windows (servicio Dnscache). |

Del catálogo, desactivadas hasta que las active en la pestaña Reglas:

| Regla | Qué permite |
|---|---|
| NTP (hora) | Ajustar el reloj mediante el servicio Hora de Windows (UDP 123). |
| Ping (IPv4) y Ping (IPv6) | Usar el comando `ping`. |
| Escritorio remoto | Aceptar conexiones de Escritorio remoto a este equipo (TCP 3389). |
| Servidor SSH | Aceptar conexiones SSH (OpenSSH Server, TCP 22). |
| Uso compartido de archivos (SMB) | Aceptar el acceso a las carpetas compartidas de este equipo (TCP 445). |

Ningún programa viene permitido: ni el navegador, ni Windows Update.

## Cuando se actualiza un programa

atfw guarda la huella (SHA-256) de cada programa permitido y vigila el archivo. Cuando cambia, por ejemplo en una actualización del navegador:

- el programa sale de la regla (si era el único programa de la regla, la regla se elimina);
- en su próximo intento de conexión, vuelve a aparecer el aviso de bloqueo;
- basta con permitirlo de nuevo.

Así se evita que un programa manipulado aproveche el permiso del original. Mover un programa a otra carpeta también cuenta como un programa distinto.

Los navegadores y otros programas que se actualizan solos pedirán permiso de nuevo después de cada actualización.

## Servicios de Windows

Muchos servicios de Windows se ejecutan dentro del mismo programa, `svchost.exe`. Sus bloqueos **no muestran aviso** (serían muchos y poco claros), pero aparecen en la pestaña **Bloqueos**.

Para permitir un servicio, cree una regla con **Programa: Servicio de Windows** y el nombre corto del servicio. Algunos ejemplos:

| Para | Servicios |
|---|---|
| Windows Update | `wuauserv`, `BITS` y `DoSvc` (Optimización de distribución) |
| Reloj | `W32Time`: basta con activar la regla **NTP (hora)** del catálogo |

Para averiguar el nombre de un servicio, abra el **Administrador de tareas**, pestaña **Servicios**: la primera columna es el nombre corto.

Algunos servicios no tienen identidad propia en Windows. Para ellos, la regla permite **cualquier** servicio de `svchost.exe` en ese protocolo y puerto, y atfw muestra un aviso en la pestaña Estado.

## Línea de comandos

`atfw.exe` hace desde la línea de comandos lo mismo que AtfwUI. Si marcó la tarea del PATH en la instalación, escriba `atfw` en cualquier símbolo del sistema; si no, use la ruta completa: `"C:\Program Files\atfw\atfw.exe"`.

| Comando | Qué hace |
|---|---|
| `atfw status` | Estado del servicio, reglas activas y filtros. |
| `atfw list` | Reglas activas (`--all`: todas, con el SHA-256 de cada programa). |
| `atfw events` | Últimos bloqueos (`--last 100`, `--follow` para seguirlos). |
| `atfw allow <programa> <protocolo> <puertos>` | Crea una regla. Opciones: `--in` (entrada), `--remote <direcciones>`, `--name <nombre>`. |
| `atfw enable <id o nombre>` | Activa una regla. |
| `atfw disable <id o nombre>` | Desactiva una regla. |
| `atfw delete <id o nombre>` | Elimina una regla creada por usted. |
| `atfw deny <programa>` | Deniega un programa (sin avisos). |
| `atfw undeny <programa>` | Quita un programa de la lista de denegados. |
| `atfw denied` | Lista los programas denegados. |
| `atfw lockdown` | Bloquea todo, incluso los programas permitidos. Consulte [Bloquear todo](#bloquear-todo). |
| `atfw lockdown off` | Vuelve a la normalidad. |
| `atfw panic` | Emergencia: desactiva el firewall. Vea más abajo. |
| `atfw version` | Versiones del programa. |
| `atfw help` | Todas las opciones. |

En `allow`, el programa puede ser la ruta de un `.exe`, `svc:<servicio>` (un servicio de Windows), `system` (el proceso System) o `any` (cualquier programa). Ejemplos:

```
atfw allow "C:\Program Files\Mozilla Firefox\firefox.exe" tcp 80,443
atfw allow svc:wuauserv tcp 80,443
atfw enable "Ping (IPv4)"
```

Los comandos que cambian reglas (`allow`, `enable`, `disable`, `delete`), `lockdown off` y `panic` requieren un símbolo del sistema **de administrador** (botón derecho en "Símbolo del sistema" → **Ejecutar como administrador**). Los de consulta, `deny`/`undeny` y `lockdown` funcionan en un símbolo del sistema normal.

## Emergencia: el equipo se quedó sin red

Si el icono está rojo, haga clic en **Volver a la normalidad**. Si nada puede conectarse y no logra resolverlo desde AtfwUI, desactive el firewall. En un símbolo del sistema **de administrador**:

```
"C:\Program Files\atfw\atfw.exe" panic
```

Esto detiene el servicio, evita que vuelva a iniciarse solo y quita todos los filtros de atfw. La red vuelve al instante. Las reglas no se eliminan.

Para volver a activar el firewall, también en un símbolo del sistema de administrador:

```
sc config AtfwService start= auto
sc start AtfwService
```

> **Atención:** detener el servicio (por ejemplo con `sc stop AtfwService`) **no** desactiva el firewall: con el servicio detenido, **todo queda bloqueado**, porque nadie verifica los programas. Para desactivarlo, use siempre `atfw panic`.

## Actualizar y desinstalar

**Actualizar:** ejecute el instalador de la versión nueva. Se conservan las reglas, los programas denegados y las opciones. Mientras se reemplazan los archivos, la red queda bloqueada unos segundos. El instalador no instala una versión anterior sobre una más reciente.

**Desinstalar:** en **Configuración → Aplicaciones**, elija **Another Tiny Firewall** → **Desinstalar**. La desinstalación quita el servicio y todos los filtros, y la red vuelve a la normalidad. Al final, pregunta si también debe eliminar las reglas y los registros: responda **No** para conservarlos para una instalación futura.

## Dónde se guardan los datos

| Archivo | Contenido |
|---|---|
| `C:\ProgramData\atfw\atfw.db` | Reglas, programas denegados, registro de bloqueos y configuración. |
| `C:\ProgramData\atfw\service.log` | El registro del servicio, útil para diagnosticar problemas. |

Solo Windows (SYSTEM) y los administradores pueden acceder a la carpeta.

## Problemas frecuentes

**El icono está gris.** AtfwUI no está conectada al servicio. Abra la pestaña **Estado**: si el servicio no está en ejecución, la red está bloqueada. En un símbolo del sistema de administrador, ejecute `sc start AtfwService`. Si no se inicia, revise `service.log` y, si necesita la red, use `atfw panic`.

**Permití el programa y sigue bloqueado.** Mire la pestaña **Bloqueos**: probablemente usa otro protocolo u otro puerto. Modifique la regla o cree otra a partir del bloqueo con **Permitir…**. Los navegadores también usan UDP 443 (QUIC).

**Un programa vuelve a estar bloqueado de repente.** Se actualizó y su archivo cambió. Permítalo de nuevo. Consulte [Cuando se actualiza un programa](#cuando-se-actualiza-un-programa).

**No aparece el aviso de un programa.** Puede estar en **Programas denegados**, ser un servicio de Windows (`svchost.exe`), o los avisos pueden estar desactivados en la pestaña **Estado**. Tampoco hay avisos para las conexiones de entrada. En todos los casos, el bloqueo aparece en la pestaña **Bloqueos**.

**Windows Update no funciona.** Permita los servicios `wuauserv`, `BITS` y `DoSvc`. Consulte [Servicios de Windows](#servicios-de-windows).

**El ping no funciona.** Active la regla **Ping (IPv4)** o **Ping (IPv6)** del catálogo.

**El reloj de Windows no se sincroniza.** Active la regla **NTP (hora)** del catálogo.

**Quiero desactivar el firewall por un tiempo.** Use [Permitir todo](#permitir-todo), que vuelve a la normalidad por sí solo al reiniciar. Para desactivar el firewall por completo, use `atfw panic` y, para volver a activarlo, los comandos de [Emergencia](#emergencia-el-equipo-se-quedó-sin-red).

## Licencia

atfw es software libre, distribuido bajo la licencia **GNU GPL v3**. El texto de la licencia está en `C:\Program Files\atfw\LICENSE.txt`.

Código fuente, novedades y reporte de problemas: <https://github.com/rchostakovis/atfw>

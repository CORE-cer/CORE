## funciones definidas por usuario

### estado actual

en CORE server, se encuentran modificado:
- declaraciones con una nueva operación UPDATE
    - syntax ejemplo: `UPDATE stream_name EVENT event_name ADD { @att: boolean }
- en catalogo cuando se recibe una declaración de tipo UPDATE
    - se agrega a la lista de atributos del evento los attributos nuevos

en user-filter, se encuentran:
- este README
- un par de ejemplos en modo offline usando los cambios de CORE server
- la implementación del procesador de funcion `processor.py`
    - funciona como un streamer de CORE
    - recibe de los clientes las funciones a implementar en formato json
        - stream_name: el nombre del stream
        - event_name: nombre del evento
        - filter_name: nombre de la función sin @
        - filter_type: tipo que retorna la función
        - filter_definition: codigo fuente de la función
    - recibe de los streamers que se deben conectar a este procesador en vez de a CORE server directamente
        - stream_id: id del stream
        - event_id: id del evento
        - attributes: lista con los valores de los atributos
        - attributes_type: lista con los tipos de los atributos
- las librerias `streamer.py` y `filter_client` que implementan una función helper para enviar datos al procesador

observaciones y carencias:
- en CORE server no se diferencia los atributos agregados de los originales ademas de que puedan iniciar con @
- `procesor.py` es un bottleneck en el flujo de datos al servidor CORE
- `procesor.py` ejecuta codigo recibido arbitariamente por lo que se debe poder confiar en los que puedan acceder a el
- `procesor.py` termina silenciosamente conexiones cuando encuentra un error mientras procesa los datos entrantes o si vienen sin los campos requeridos
- `streamer.py` y `filter_client.py` crean una nueva conexion por llamada, deberian mantener la misma si es que es posible
- si el función necesita de libreria de python esta deben estar disponibles o ser importables desde `procesor.py`

### recomendaciones
- En CORE server distinguir los attributos originales de los agregados
- En CORE server que pueda manejar datos faltante, nulos o adicionales que no esten en el schema
- En CORE server que pueda recibir los datos faltantes tarde
    - se podrian identificar las tuplas por timestamp o por algun id unico
    - esto permitiria que los resultados de los filtros lleguen indepedientemente de los datos originales
- los puntos anteriores permitiria eliminar el mutex en `procesor.py`
- Los temas de seguridad y del ambiente de ejecución de las funciones requieren que esten bien pensadas en como hacerse
    - posiblemente los usuarios quieran que ademas de las funciones puedan controlar el ambiente para, por ejemplo, que incluya librerias o otras depedencias
    - una posible solución es ocupar maquinas virtuales ocontenedores para manejar el ambiente de ejecución pero eso tienen sus desventajas
    - otra si se implementan las recomendaciones anteriores es que el usuario sea el encargado de ejecutar el procesador pero habria que tener mas cuidado para que los atributos de un usuario no se mezclen con otro
- para facilitar el desarrollo de herramientas que manejen tuplas de datos que se envian al server recomiendo definir un formato de datos agnostico a C++ y asi no tener que depender de la implementación de pycer para la serialización

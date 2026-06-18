
Генерация самоподписанных файлов сертификата
openssl req -newkey rsa:2048 -nodes -keyout prvtkey.pem -x509 -days 3650 -out servercert.pem -subj "/C=BY/ST=Minsk/L=Minsk/O=Peleng/OU=AS-70/CN=*.peleng.by"

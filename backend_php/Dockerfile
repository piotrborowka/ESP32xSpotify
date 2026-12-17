FROM php:8.2-apache

RUN apt-get update && apt-get install -y --no-install-recommends libjpeg-dev libpng-dev \
    && docker-php-ext-configure gd --with-jpeg \
    && docker-php-ext-install gd \
    && rm -rf /var/lib/apt/lists/*

# Hide PHP/Apache versions and keep errors out of responses.
COPY php.ini /usr/local/etc/php/conf.d/zz-relay.ini
RUN printf 'ServerTokens Prod\nServerSignature Off\n' > /etc/apache2/conf-enabled/zz-relay.conf

# Only public/ is web-served. lib/, config.php and data/ sit one level up.
COPY public/ /var/www/html/
COPY lib/ /var/www/lib/
RUN mkdir -p /var/www/data && chown www-data:www-data /var/www/data && chmod 700 /var/www/data

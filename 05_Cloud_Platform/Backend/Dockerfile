FROM python:3.12-slim
WORKDIR /srv
RUN pip install --no-cache-dir "fastapi>=0.110" "uvicorn>=0.29" "paho-mqtt>=2.0" && useradd -r tcu && mkdir /data && chown tcu /data
COPY Backend/app Backend/app
COPY Database Database
COPY Dashboard Dashboard
USER tcu
WORKDIR /srv/Backend
CMD ["uvicorn", "--factory", "app.main:create_app", "--host", "0.0.0.0", "--port", "8000"]

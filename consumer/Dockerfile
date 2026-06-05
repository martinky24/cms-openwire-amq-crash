FROM python:3.12-slim

RUN pip install --no-cache-dir "stomp.py>=8,<9"

WORKDIR /app
COPY consumer.py /app/consumer.py

CMD ["python", "-u", "consumer.py"]

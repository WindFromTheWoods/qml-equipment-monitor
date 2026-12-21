FROM python:3.12-slim
WORKDIR /simulator
COPY requirements.txt .
RUN pip install --no-cache-dir -r requirements.txt
COPY simulator.py .
USER 65534:65534
ENTRYPOINT ["python", "-u", "simulator.py"]

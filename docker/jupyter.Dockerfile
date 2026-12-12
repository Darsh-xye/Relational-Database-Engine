# Jupyter image with pandas, SQLAlchemy and the minidb driver preinstalled
FROM python:3.12-slim

RUN pip install --no-cache-dir jupyterlab pandas sqlalchemy matplotlib

COPY python /opt/minidb-python
RUN pip install --no-cache-dir /opt/minidb-python

RUN useradd --create-home --uid 1000 analyst
USER analyst
WORKDIR /home/analyst/notebooks

EXPOSE 8888
CMD ["jupyter", "lab", "--ip=0.0.0.0", "--port=8888", "--no-browser"]

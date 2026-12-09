Import("env")

from os.path import join

framework = env.PioPlatform().get_package_dir("framework-arduinoespressif32")
env.Replace(VFD_ESPOTA=join(framework, "tools", "espota.py"))

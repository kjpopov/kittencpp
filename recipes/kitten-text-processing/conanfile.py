import shutil
import sys
from pathlib import Path
from subprocess import check_call

from conan import ConanFile
from conan.tools.cmake import CMake, CMakeToolchain, cmake_layout
from conan.tools.files import get, replace_in_file


class KittenTextProcessing(ConanFile):
    name = "kitten-text-processing"
    version = "0.1.0"
    homepage = "https://github.com/KittenML/kitten-text-processing"
    license = "Apache-2.0 AND MIT"
    package_type = "static-library"
    settings = "os", "arch", "compiler", "build_type"

    def layout(self):
        cmake_layout(self)

    def source(self):
        get(self, "https://codeload.github.com/KittenML/kitten-text-processing/tar.gz/"
            "1988d61ca82d51ad11cb4a541ac61e1f46677eb4",
            sha256="85b707887280bfec225a348cc5b49944153397f248c073483fe2adbc2bd01910",
            filename="kitten-text-processing.tar.gz", strip_root=True)
        # Clang with libstdc++ instantiates pair<string, Value> before Value is
        # complete. vector supports a forward-declared element since C++17.
        replace_in_file(self, "cpp/src/normalizer.cpp",
                        "    std::vector<std::pair<std::string,Value>> fields;",
                        """    // Modified by kittencpp for Clang/libstdc++ compatibility.
    struct Field;
    std::vector<Field> fields;
};
struct Value::Field {
    Field(std::string key, Value value) : first(std::move(key)), second(std::move(value)) {}
    std::string first;
    Value second;""")

    def generate(self):
        toolchain = CMakeToolchain(self)
        toolchain.variables.update({
            "BUILD_SHARED_LIBS": False,
            "CMAKE_POSITION_INDEPENDENT_CODE": True,
            "BUILD_TESTING": False,
            "KITTEN_BUILD_CLI": False,
            "KITTEN_DATA_DIR": str(Path(self.build_folder) / "grammar"),
            "CMAKE_INSTALL_LIBDIR": "lib",
        })
        toolchain.generate()

    def build(self):
        # Limit the upstream checksum-verifying exporter to the English grammar.
        source = Path(self.source_folder)
        build = Path(self.build_folder)
        shutil.copytree(source / "kitten_text_processing/data/en", build / "input/en", dirs_exist_ok=True)
        check_call([sys.executable, "-I", source / "tools/export_cpp_data.py",
                    "--source", build / "input", "--output", build / "grammar"])
        cmake = CMake(self)
        cmake.configure()
        cmake.build()

    def package(self):
        # Upstream installs LICENSE, LICENSE-SACREMOSES and NOTICE alongside the data.
        CMake(self).install()

    def package_info(self):
        self.cpp_info.libs = ["kitten_text_processing"]
        self.cpp_info.resdirs = ["share/kitten_text_processing"]
        # Use upstream's relocatable config, including KittenTextProcessing_DATA_DIR.
        self.cpp_info.set_property("cmake_find_mode", "none")
        self.cpp_info.builddirs = ["lib/cmake/KittenTextProcessing"]

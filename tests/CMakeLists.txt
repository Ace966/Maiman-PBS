add_executable(CommunicationFoundationTests tst_communicationfoundation.cpp)
set_target_properties(CommunicationFoundationTests PROPERTIES AUTOMOC ON)
target_link_libraries(CommunicationFoundationTests
    PRIVATE MaimanPBS::Communication Qt6::Test
)

add_executable(SerialDataSourceTests tst_serialdatasource.cpp)
set_target_properties(SerialDataSourceTests PROPERTIES AUTOMOC ON)
target_link_libraries(SerialDataSourceTests
    PRIVATE MaimanPBS::Communication Qt6::Test
)

add_test(NAME communication_foundation
    COMMAND CommunicationFoundationTests -o -,txt
        -o "${CMAKE_CURRENT_BINARY_DIR}/communication-foundation.txt,txt"
)
add_test(NAME serial_data_source
    COMMAND SerialDataSourceTests -o -,txt
        -o "${CMAKE_CURRENT_BINARY_DIR}/serial-data-source.txt,txt"
)
add_executable(CommunicationWorkerTests tst_communicationworker.cpp)
set_target_properties(CommunicationWorkerTests PROPERTIES AUTOMOC ON)
target_link_libraries(CommunicationWorkerTests PRIVATE MaimanPBS::Communication Qt6::Test)
add_test(NAME communication_worker COMMAND CommunicationWorkerTests -o -,txt
    -o "${CMAKE_CURRENT_BINARY_DIR}/communication-worker.txt,txt")
add_executable(PICTextProtocolTests tst_pictextprotocol.cpp)
set_target_properties(PICTextProtocolTests PROPERTIES AUTOMOC ON)
target_link_libraries(PICTextProtocolTests PRIVATE MaimanPBS::Communication Qt6::Test)
add_test(NAME pic_text_protocol COMMAND PICTextProtocolTests -o -,txt
    -o "${CMAKE_CURRENT_BINARY_DIR}/pic-text-protocol.txt,txt")
add_executable(DeviceRepositoryTests tst_devicerepository.cpp)
set_target_properties(DeviceRepositoryTests PROPERTIES AUTOMOC ON)
# Communication is test-only: one decoded Response compatibility case.
target_link_libraries(DeviceRepositoryTests PRIVATE MaimanPBS::Model MaimanPBS::Communication Qt6::Test)
add_test(NAME device_repository COMMAND DeviceRepositoryTests -o -,txt
    -o "${CMAKE_CURRENT_BINARY_DIR}/device-repository.txt,txt")
add_executable(XmlConfigLoaderTests tst_xmlconfigloader.cpp)
set_target_properties(XmlConfigLoaderTests PROPERTIES AUTOMOC ON)
target_link_libraries(XmlConfigLoaderTests PRIVATE MaimanPBS::Config Qt6::Test)
add_test(NAME xml_config_loader COMMAND XmlConfigLoaderTests -o -,txt
    -o "${CMAKE_CURRENT_BINARY_DIR}/xml-config-loader.txt,txt")

add_executable(DeviceFactoryTests tst_devicefactory.cpp)
set_target_properties(DeviceFactoryTests PROPERTIES AUTOMOC ON)
target_link_libraries(DeviceFactoryTests PRIVATE MaimanPBS::Config Qt6::Test)
add_test(NAME device_factory COMMAND DeviceFactoryTests -o -,txt
    -o "${CMAKE_CURRENT_BINARY_DIR}/device-factory.txt,txt")

add_executable(GuiFactoryTests tst_guifactory.cpp)
set_target_properties(GuiFactoryTests PROPERTIES AUTOMOC ON)
target_link_libraries(GuiFactoryTests PRIVATE MaimanPBS::GuiConfig MaimanPBS::Config Qt6::Test)
add_test(NAME gui_factory COMMAND GuiFactoryTests -o -,txt
    -o "${CMAKE_CURRENT_BINARY_DIR}/gui-factory.txt,txt")

add_executable(DeviceServiceTests tst_deviceservice.cpp)
set_target_properties(DeviceServiceTests PROPERTIES AUTOMOC ON)
target_link_libraries(DeviceServiceTests PRIVATE MaimanPBS::Service MaimanPBS::Config MaimanPBS::GuiConfig Qt6::Test)
add_test(NAME device_service COMMAND DeviceServiceTests -o -,txt
    -o "${CMAKE_CURRENT_BINARY_DIR}/device-service.txt,txt")

add_executable(TcpDataSourceTests tst_tcpdatasource.cpp)
set_target_properties(TcpDataSourceTests PROPERTIES AUTOMOC ON)
target_link_libraries(TcpDataSourceTests PRIVATE MaimanPBS::Service Qt6::Test)
add_test(NAME tcp_data_source COMMAND TcpDataSourceTests -o -,txt
    -o "${CMAKE_CURRENT_BINARY_DIR}/tcp-data-source.txt,txt")

# Manual only: CTest must not depend on the Python emulator.
add_executable(EmulatorSmokeTests tcp_emulator_smoke.cpp)
set_target_properties(EmulatorSmokeTests PROPERTIES AUTOMOC ON)
target_link_libraries(EmulatorSmokeTests PRIVATE MaimanPBS::Service MaimanPBS::Config Qt6::Test)

add_executable(XmlParserTests tst_xmlparser.cpp)
set_target_properties(XmlParserTests PROPERTIES AUTOMOC ON)
target_link_libraries(XmlParserTests PRIVATE MaimanPBS::Xml Qt6::Test)
add_test(NAME xml_parser COMMAND XmlParserTests -o -,txt
    -o "${CMAKE_CURRENT_BINARY_DIR}/xml-parser.txt,txt")

set_tests_properties(communication_foundation serial_data_source communication_worker pic_text_protocol device_repository xml_config_loader xml_parser device_factory gui_factory device_service tcp_data_source PROPERTIES TIMEOUT 15)
# The full Worker suite exceeds 15s; its individual timing assertions are unchanged.
set_tests_properties(communication_worker PROPERTIES TIMEOUT 30)
# Full lifecycle/command/polling suite reaches the 15s process limit on Windows; case deadlines stay unchanged.
set_tests_properties(device_service PROPERTIES TIMEOUT 30)

# Make CTest find Qt and compiler runtime DLLs without a deployment step.
if(WIN32)
    set(runtime_environment
        "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
    )
    if(MINGW)
        get_filename_component(compiler_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
        list(APPEND runtime_environment "PATH=path_list_prepend:${compiler_bin}")
    endif()
    set_tests_properties(communication_foundation serial_data_source communication_worker pic_text_protocol device_repository xml_config_loader xml_parser device_factory gui_factory device_service tcp_data_source PROPERTIES
        ENVIRONMENT_MODIFICATION "${runtime_environment}"
    )
endif()

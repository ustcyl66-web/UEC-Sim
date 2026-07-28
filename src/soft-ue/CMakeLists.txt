build_lib(
  LIBNAME soft-ue
  SOURCE_FILES
    helper/soft-ue-helper.cc
    model/common/soft-ue-packet-tag.cc
    model/ses/ses-manager.cc
    model/ses/operation-metadata.cc
    model/ses/msn-entry.cc
    model/pds/pds-manager.cc
    model/pds/pds-header.cc
    model/pds/pds-statistics.cc
    model/pdc/pdc-base.cc
    model/pdc/ipdc.cc
    model/pdc/tpdc.cc
    model/pdc/rto-timer/rto-timer.cc
    model/network/soft-ue-net-device.cc
    model/network/soft-ue-channel.cc
    model/link/uec-cbfc.cc
    model/link/uec-cbfc-header.cc
    model/link/uec-cbfc-tag.cc
    model/link/uec-llr.cc
    model/link/uec-llr-header.cc
    model/link/uec-llr-tag.cc
    model/link/uec-scheme2.cc
    model/link/uec-cbfc-baseline.cc
    model/link/uec-scheme1.cc
  HEADER_FILES
    helper/soft-ue-helper.h
    model/common/transport-layer.h
    model/common/soft-ue-packet-tag.h
    model/ses/ses-manager.h
    model/ses/operation-metadata.h
    model/ses/msn-entry.h
    model/pds/pds-manager.h
    model/pds/pds-common.h
    model/pdc/pdc-base.h
    model/pdc/ipdc.h
    model/pdc/tpdc.h
    model/pdc/rto-timer/rto-timer.h
    model/network/soft-ue-net-device.h
    model/network/soft-ue-channel.h
    model/link/uec-cbfc.h
    model/link/uec-cbfc-header.h
    model/link/uec-cbfc-tag.h
    model/link/uec-llr.h
    model/link/uec-llr-header.h
    model/link/uec-llr-tag.h
    model/link/uec-scheme2.h
    model/link/uec-cbfc-baseline.h
    model/link/uec-scheme1.h
  LIBRARIES_TO_LINK ${libnetwork} ${libapplications} ${libinternet} ${libtraffic-control} ${libmobility} ${libcore}
  )

add_executable(ses-manager-test test/ses-manager-test.cc)
target_link_libraries(ses-manager-test ${libsoft-ue})

add_executable(pds-manager-test test/pds-manager-test.cc)
target_link_libraries(pds-manager-test ${libsoft-ue})

add_executable(pds-full-test test/pds-full-test.cc)
target_link_libraries(pds-full-test ${libsoft-ue} ${libnetwork} ${libapplications} ${libinternet} ${libtraffic-control} ${libmobility})

add_executable(uec-cbfc-test test/uec-cbfc-test.cc)
target_link_libraries(uec-cbfc-test ${libsoft-ue} ${libnetwork} ${libcore})

add_executable(uec-llr-test test/uec-llr-test.cc)
target_link_libraries(uec-llr-test ${libsoft-ue} ${libnetwork} ${libcore})

add_executable(uec-scheme2-test test/uec-scheme2-test.cc)
target_link_libraries(uec-scheme2-test ${libsoft-ue} ${libnetwork} ${libcore})

add_executable(uec-cbfc-baseline-test test/uec-cbfc-baseline-test.cc)
target_link_libraries(uec-cbfc-baseline-test ${libsoft-ue} ${libnetwork} ${libcore})

add_executable(uec-scheme1-test test/uec-scheme1-test.cc)
target_link_libraries(uec-scheme1-test ${libsoft-ue} ${libnetwork} ${libcore})

install(TARGETS ses-manager-test pds-manager-test pds-full-test uec-cbfc-test uec-llr-test uec-scheme2-test uec-cbfc-baseline-test uec-scheme1-test DESTINATION bin)

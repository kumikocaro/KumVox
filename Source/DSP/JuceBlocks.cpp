#include "JuceBlocks.h"

#include "Amp/NamAmpBlock.h"
#include "Cab/IrLoaderBlock.h"
#include "Drive/OverdriveBlock.h"
#include "Pitch/SamplerBlock.h"
#include "Voice/GritBlocks.h"
#include "../Graph/BlockFactory.h"

namespace kumvox
{
void registerJuceBlocks()
{
    registerStoreCreator (BlockType::NamAmp,   [] (StoreId id) -> std::shared_ptr<ParamStore> { return std::make_shared<NamAmpBlock> (id); });
    registerStoreCreator (BlockType::Overdrive, [] (StoreId id) -> std::shared_ptr<ParamStore> { return std::make_shared<OverdriveBlock> (id); });
    registerStoreCreator (BlockType::IrLoader, [] (StoreId id) -> std::shared_ptr<ParamStore> { return std::make_shared<IrLoaderBlock> (id); });
    registerStoreCreator (BlockType::Sampler,  [] (StoreId id) -> std::shared_ptr<ParamStore> { return std::make_shared<SamplerBlock> (id); });
    registerStoreCreator (BlockType::VoiceDrive, [] (StoreId id) -> std::shared_ptr<ParamStore> { return std::make_shared<VoiceDriveBlock> (id); });
    registerStoreCreator (BlockType::Speaker,  [] (StoreId id) -> std::shared_ptr<ParamStore> { return std::make_shared<SpeakerBlock> (id); });
}
} // namespace kumvox

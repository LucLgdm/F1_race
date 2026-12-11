/* ****************************************** */
/*   Network.hpp                              */
/*                                            */
/*   By: Luc <lucdemercey@gmail.com>          */
/*                                            */
/*   Created: 2026/10/11 21:55:40 by Luc      */
/*   Updated: 2026/10/11 21:55:40 by Luc      */
/* ****************************************** */

#pragma once

#include <span>
#include <vector>
#include <utility>

#include "ML/Layer.hpp"

class Network {
	public:
		explicit Network(std::vector<Layer> layers);

		[[nodiscard]] std::vector<float> forward(std::span<const float> inputs) const;
		float train(std::span<const float> inputs, std::span<const float> targets, float learningRate);
		void mutate(float probability, float strength, std::mt19937& generator);
		// Same network with a wider input vector: input i moves to mapping[i],
		// the new inputs get zero weights, so the outputs are unchanged.
		[[nodiscard]] Network remapInputs(std::size_t inputCount, std::span<const std::size_t> mapping) const;
		[[nodiscard]] std::size_t inputCount() const noexcept { return _layers.front().inputCount(); }
		[[nodiscard]] std::size_t outputCount() const noexcept { return _layers.back().outputCount(); }

	private:
		std::vector<Layer> _layers;
	friend class ChampionIO;
};
